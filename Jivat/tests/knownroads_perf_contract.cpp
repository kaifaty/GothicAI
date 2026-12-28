#include "game/knownroads.h"

#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <new>
#include <queue>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

static_assert(std::is_default_constructible_v<KnownRoads::Guidance>,
              "KnownRoads::Guidance must remain default constructible");
static_assert(std::is_copy_constructible_v<KnownRoads::Guidance> &&
                  std::is_copy_assignable_v<KnownRoads::Guidance>,
              "KnownRoads::Guidance must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<KnownRoads::Guidance> &&
                  std::is_nothrow_move_assignable_v<KnownRoads::Guidance>,
              "KnownRoads::Guidance must preserve nothrow move semantics");
static_assert(std::is_copy_constructible_v<KnownRoads::Path> &&
                  std::is_copy_assignable_v<KnownRoads::Path>,
              "KnownRoads::Path must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<KnownRoads::Path> &&
                  std::is_nothrow_move_assignable_v<KnownRoads::Path>,
              "KnownRoads::Path must preserve nothrow move semantics");

#if defined(__has_feature)
#  if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
#    define GOTHIC_KNOWNROADS_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_KNOWNROADS_HAS_ASAN) && (defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__))
#  define GOTHIC_KNOWNROADS_HAS_ASAN 1
#endif
#if !defined(GOTHIC_KNOWNROADS_HAS_ASAN)
#  define GOTHIC_KNOWNROADS_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_KNOWNROADS_HAS_ASAN == 0);

#if !GOTHIC_KNOWNROADS_HAS_ASAN
struct AllocTrackerState final {
  bool     active = false;
  uint64_t count  = 0;
  uint64_t bytes  = 0;
  };

thread_local AllocTrackerState g_allocTracker{};

void* trackedMallocNoThrow(std::size_t size) noexcept {
  if(size == 0)
    size = 1;
  void* p = std::malloc(size);
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += uint64_t(size);
    }
  return p;
  }

void* trackedMalloc(std::size_t size) {
  void* p = trackedMallocNoThrow(size);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void* trackedAlignedMallocNoThrow(std::size_t size, std::align_val_t al) noexcept {
  if(size == 0)
    size = 1;
  const std::size_t align = std::max(static_cast<std::size_t>(al), sizeof(void*));
  if(size > std::numeric_limits<std::size_t>::max() - align + 1u)
    return nullptr;
  const std::size_t padded = ((size + align - 1u) / align) * align;
#if defined(_WIN32)
  void* p = _aligned_malloc(padded, align);
#else
  void* p = std::aligned_alloc(align, padded);
#endif
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += uint64_t(size);
    }
  return p;
  }

void* trackedAlignedMalloc(std::size_t size, std::align_val_t al) {
  void* p = trackedAlignedMallocNoThrow(size, al);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void trackedFree(void* ptr) noexcept {
  std::free(ptr);
  }

void trackedAlignedFree(void* ptr) noexcept {
#if defined(_WIN32)
  _aligned_free(ptr);
#else
  std::free(ptr);
#endif
  }

struct ScopedAllocCounter final {
  uint64_t& outCount;
  uint64_t& outBytes;

  ScopedAllocCounter(uint64_t& countDst, uint64_t& bytesDst) noexcept
    : outCount(countDst), outBytes(bytesDst) {
    g_allocTracker.count = 0;
    g_allocTracker.bytes = 0;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    g_allocTracker.active = true;
    }

  ~ScopedAllocCounter() noexcept {
    g_allocTracker.active = false;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    outCount = g_allocTracker.count;
    outBytes = g_allocTracker.bytes;
    }

  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };
#else
struct ScopedAllocCounter final {
  uint64_t& outCount;
  uint64_t& outBytes;

  ScopedAllocCounter(uint64_t& countDst, uint64_t& bytesDst) noexcept
    : outCount(countDst), outBytes(bytesDst) {
    outCount = 0;
    outBytes = 0;
    }

  ~ScopedAllocCounter() noexcept                         = default;
  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };
#endif

} // namespace

#if !GOTHIC_KNOWNROADS_HAS_ASAN
void* operator new(std::size_t size) { return trackedMalloc(size); }
void* operator new[](std::size_t size) { return trackedMalloc(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new(std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new[](std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new(std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
  return trackedAlignedMallocNoThrow(size, al);
  }
void* operator new[](std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
  return trackedAlignedMallocNoThrow(size, al);
  }

void operator delete(void* ptr) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, std::size_t) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr, std::size_t) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, const std::nothrow_t&) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr, const std::nothrow_t&) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete(void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(ptr); }
#endif

namespace {

using Tempest::Vec3;

void require(bool condition, const char* message) {
  if(condition)
    return;
  std::fprintf(stderr, "FAIL: %s\n", message);
  std::exit(EXIT_FAILURE);
  }

void requireNearD(double actual, double expected, double tol, const char* message) {
  if(std::isfinite(actual) && std::abs(actual - expected) <= tol)
    return;
  std::fprintf(stderr, "FAIL: %s (actual=%.12g expected=%.12g tol=%.3g)\n",
               message, actual, expected, tol);
  std::exit(EXIT_FAILURE);
  }

void requireNearF(float actual, float expected, float tol, const char* message) {
  if(std::isfinite(actual) && std::abs(actual - expected) <= tol)
    return;
  std::fprintf(stderr, "FAIL: %s (actual=%.9g expected=%.9g tol=%.3g)\n",
               message, double(actual), double(expected), double(tol));
  std::exit(EXIT_FAILURE);
  }

template <class T>
inline void doNotOptimize(const T& value) {
#if defined(__clang__) || defined(__GNUC__)
  asm volatile("" : : "g"(&value) : "memory");
#else
  std::atomic_signal_fence(std::memory_order_seq_cst);
  (void)value;
#endif
  }

// ============================================================================
// Faithful pre-optimization BaselineKnownRoads snapshot (origin/main)
// ============================================================================

class BaselineKnownRoads final {
  public:
    static constexpr size_t invalid             = KnownRoads::invalid;
    static constexpr float  neighborhoodCm      = KnownRoads::neighborhoodCm;
    static constexpr float  majorRangeCm        = KnownRoads::majorRangeCm;
    static constexpr float  guidanceLookaheadCm = KnownRoads::guidanceLookaheadCm;
    static constexpr float  guidanceReplanCm    = KnownRoads::guidanceReplanCm;
    static constexpr float  guidanceWindowCm    = KnownRoads::guidanceWindowCm;
    static constexpr size_t startCandidates     = KnownRoads::startCandidates;

    using Passage      = KnownRoads::Passage;
    using PassageCheck = KnownRoads::PassageCheck;
    using Node         = KnownRoads::Node;
    using Edge         = KnownRoads::Edge;
    using Knowledge    = KnownRoads::Knowledge;
    using Path         = KnownRoads::Path;

    struct Guidance final {
      Path               route;
      std::vector<Vec3>  polyline;
      Vec3               goal               = {};
      Vec3               carrot             = {};
      double             progressCm         = 0;
      double             knownLengthCm      = 0;
      double             remainingKnownCm   = 0;
      bool               initialized        = false;
      bool               beyondKnown        = false;
      bool               rebuilt            = false;
      bool               caughtUp           = false;
      bool               projectionRejected = false;
      };

    BaselineKnownRoads(std::vector<Node> nodes, std::vector<Edge> edges)
      : graphNodes(std::move(nodes)), graphEdges(std::move(edges)),
        adjacency(graphNodes.size()), majorNodes(graphNodes.size(), 0) {
      for(size_t i = 0; i < graphNodes.size(); ++i) {
        const auto& p = graphNodes[i].position;
        if(!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
          throw std::invalid_argument("BaselineKnownRoads: non-finite node position");
        }
      for(size_t i = 0; i < graphEdges.size(); ++i) {
        const auto& edge = graphEdges[i];
        if(edge.a >= graphNodes.size() || edge.b >= graphNodes.size() ||
           !std::isfinite(edge.lengthCm) || edge.lengthCm < 0)
          throw std::invalid_argument("BaselineKnownRoads: invalid graph edge");
        adjacency[edge.a].push_back(i);
        if(edge.b != edge.a)
          adjacency[edge.b].push_back(i);
        if(edge.major)
          majorNodes[edge.a] = majorNodes[edge.b] = 1;
        }
      }

    size_t nearest(const Vec3& position) const {
      size_t result = invalid;
      double best   = std::numeric_limits<double>::infinity();
      for(size_t i = 0; i < graphNodes.size(); ++i) {
        const double distance = double((graphNodes[i].position - position).quadLength());
        if(distance < best) {
          result = i;
          best   = distance;
          }
        }
      return result;
      }

    Knowledge build(const std::vector<size_t>& routineNodes, const Vec3& spawn,
                    bool stranger = false) const {
      Knowledge result;
      result.nodes.assign(graphNodes.size(), 0);
      result.edges.assign(graphEdges.size(), 0);
      std::vector<size_t> routine;
      for(size_t node : routineNodes)
        if(node < graphNodes.size())
          routine.push_back(node);
      result.stranger      = stranger || routine.empty();
      const size_t arrival = nearest(spawn);
      if(result.stranger) {
        learnMajor(result, result.nodes, arrival);
        return result;
        }

      learnNeighborhood(result, routine);
      const auto neighborhood = result.nodes;
      for(size_t i = 0; i < routine.size(); ++i) {
        const size_t next = routine[(i + 1) % routine.size()];
        if(routine[i] == next)
          continue;
        const auto found = search({{routine[i], 0}}, nullptr, false);
        learnPath(result, found, next);
        }
      learnMajor(result, neighborhood, arrival);
      return result;
      }

    bool add(Knowledge& knowledge, const std::vector<size_t>& destinationNodes) const {
      validate(knowledge);
      Knowledge destination;
      destination.nodes.assign(graphNodes.size(), 0);
      destination.edges.assign(graphEdges.size(), 0);
      learnNeighborhood(destination, destinationNodes);

      Seeds sources;
      for(size_t i = 0; i < graphNodes.size(); ++i)
        if(knowledge.nodes[i] && majorNodes[i])
          sources.push_back({i, 0});
      const auto connector = search(sources, nullptr, true);
      size_t     end       = invalid;
      double     best      = std::numeric_limits<double>::infinity();
      for(size_t i = 0; i < graphNodes.size(); ++i)
        if(destination.nodes[i] && majorNodes[i] && connector.distance[i] < best) {
          best = connector.distance[i];
          end  = i;
          }
      learnPath(knowledge, connector, end);
      for(size_t i = 0; i < graphNodes.size(); ++i)
        knowledge.nodes[i] |= destination.nodes[i];
      for(size_t i = 0; i < graphEdges.size(); ++i)
        knowledge.edges[i] |= destination.edges[i];
      return end != invalid;
      }

    Path path(const Knowledge& knowledge, const Vec3& start, const Vec3& goal,
              const PassageCheck& passage = {}, size_t departure = invalid) const {
      validate(knowledge);
      Path                                  result;
      size_t                                begin        = invalid;
      double                                closestStart = std::numeric_limits<double>::infinity();
      std::vector<std::pair<double, size_t>> candidates;
      for(size_t i = 0; i < graphNodes.size(); ++i) {
        if(!knowledge.nodes[i])
          continue;
        const double distance = double((graphNodes[i].position - start).quadLength());
        if(passage)
          candidates.push_back({distance, i});
        if(distance < closestStart) {
          closestStart = distance;
          begin        = i;
          }
        }
      if(passage && begin != invalid) {
        const size_t count = std::min(candidates.size(), startCandidates);
        std::partial_sort(candidates.begin(), candidates.begin() + std::ptrdiff_t(count), candidates.end());
        result.startFallback = true;
        for(size_t k = 0; k < count; ++k) {
          if(passage(start, graphNodes[candidates[k].second].position) == Passage::Closed) {
            ++result.startSkipped;
            continue;
            }
          begin                = candidates[k].second;
          closestStart         = candidates[k].first;
          result.startFallback = false;
          break;
          }
        if(result.startFallback) {
          result.startSkipped = 0;
          if(departure < graphNodes.size() && knowledge.nodes[departure]) {
            begin                 = departure;
            closestStart          = double((graphNodes[departure].position - start).quadLength());
            result.startDeparture = true;
            }
          }
        }
      if(begin == invalid) {
        const auto offset  = goal - start;
        result.remainingCm = double(offset.length());
        if(result.remainingCm > 0)
          result.direction = offset / float(result.remainingCm);
        return result;
        }
      result.startOffsetCm = std::sqrt(closestStart);
      const auto found     = search({{begin, 0}}, &knowledge.edges, false);
      size_t     end       = begin;
      double     closestGoal = std::numeric_limits<double>::infinity();
      for(size_t i = 0; i < graphNodes.size(); ++i) {
        if(!knowledge.nodes[i])
          continue;
        const double distance = double((graphNodes[i].position - goal).quadLength());
        if(distance <= 1.)
          result.goalInKnown = true;
        if(!std::isfinite(found.distance[i]))
          continue;
        if(distance < closestGoal) {
          closestGoal = distance;
          end         = i;
          }
        }
      result.lengthCm    = found.distance[end];
      result.remainingCm = std::sqrt(closestGoal);
      if(result.remainingCm > 0)
        result.direction = (goal - graphNodes[end].position) / float(result.remainingCm);
      result.nodes.push_back(end);
      while(found.previous[end] != invalid) {
        const size_t id = found.previous[end];
        result.edges.push_back(id);
        end = other(id, end);
        result.nodes.push_back(end);
        }
      std::reverse(result.nodes.begin(), result.nodes.end());
      std::reverse(result.edges.begin(), result.edges.end());
      return result;
      }

    void updateGuidance(const Knowledge& knowledge, const Vec3& position,
                        const Vec3& goal, Guidance& guidance,
                        const PassageCheck& passage = {}) const {
      validate(knowledge);
      guidance.rebuilt            = false;
      guidance.caughtUp           = false;
      guidance.projectionRejected = false;
      bool rebuild                = !guidance.initialized || (goal - guidance.goal).quadLength() > .0001f;
      if(!rebuild && !guidance.polyline.empty()) {
        rebuild = !guidance.beyondKnown && project(guidance.polyline, position).distanceCm > guidanceReplanCm;
        if(!rebuild) {
          guidance.progressCm = windowProgress(guidance.polyline, position,
                                               guidance.progressCm - guidanceWindowCm,
                                               guidance.progressCm + guidanceWindowCm,
                                               guidance.progressCm);
          if(!guidance.beyondKnown)
            guidance.caughtUp = catchUp(guidance.polyline, position, guidance.progressCm, passage);
          }
        }
      if(rebuild) {
        size_t departure = invalid;
        if(guidance.initialized && (goal - guidance.goal).quadLength() <= .0001f && !guidance.route.nodes.empty()) {
          size_t at    = 0;
          double along = 0;
          for(size_t i = 0; i + 1 < guidance.polyline.size(); ++i) {
            along += double((guidance.polyline[i + 1] - guidance.polyline[i]).length());
            if(along > guidance.progressCm)
              break;
            at = i + 1;
            }
          departure = guidance.route.nodes[std::min(at, guidance.route.nodes.size() - 1)];
          }
        guidance             = Guidance{};
        guidance.initialized = guidance.rebuilt = true;
        guidance.goal        = goal;
        guidance.route       = path(knowledge, position, goal, passage, departure);
        for(const auto node : guidance.route.nodes)
          guidance.polyline.push_back(graphNodes[node].position);
        for(size_t i = 0; i + 1 < guidance.polyline.size(); ++i)
          guidance.knownLengthCm += double((guidance.polyline[i + 1] - guidance.polyline[i]).length());
        if(!guidance.polyline.empty()) {
          guidance.progressCm = windowProgress(guidance.polyline, position, 0,
                                               guidance.route.startOffsetCm + guidanceWindowCm, 0);
          if(passage && guidance.progressCm > 0 &&
             passage(position, pointAt(guidance.polyline, guidance.progressCm)) == Passage::Closed) {
            guidance.progressCm         = 0;
            guidance.projectionRejected = true;
            }
          guidance.caughtUp = catchUp(guidance.polyline, position, guidance.progressCm, passage);
          }
        }
      guidance.remainingKnownCm = std::max(0., guidance.knownLengthCm - guidance.progressCm);
      guidance.beyondKnown      = guidance.beyondKnown || guidance.remainingKnownCm <= guidanceLookaheadCm;
      guidance.carrot           = guidance.beyondKnown ? goal :
                                  pointAt(guidance.polyline, guidance.progressCm + guidanceLookaheadCm);
      }

  private:
    struct Projection final {
      Vec3   point      = {};
      size_t segment    = 0;
      double alongCm    = 0;
      double distanceCm = 0;
      };

    struct Sample final {
      double alongCm    = 0;
      double distanceCm = 0;
      };

    static Projection project(const std::vector<Vec3>& line, const Vec3& position) {
      if(line.empty())
        return {};
      Projection result;
      result.point = line.front();
      double best  = double((position - line.front()).quadLength());
      double along = 0;
      for(size_t i = 0; i + 1 < line.size(); ++i) {
        const auto   edge     = line[i + 1] - line[i];
        const double squared  = double(edge.quadLength());
        const double length   = std::sqrt(squared);
        const auto   delta    = position - line[i];
        const double dot      = double(delta.x) * edge.x + double(delta.y) * edge.y + double(delta.z) * edge.z;
        const double t        = squared > 0 ? std::clamp(dot / squared, 0., 1.) : 0.;
        const auto   point    = line[i] + edge * float(t);
        const double distance = double((point - position).quadLength());
        if(distance < best) {
          best           = distance;
          result.point   = point;
          result.segment = i;
          result.alongCm = along + t * length;
          }
        along += length;
        }
      result.distanceCm = std::sqrt(best);
      return result;
      }

    static std::vector<Sample> samples(const std::vector<Vec3>& line, const Vec3& position,
                                       double fromCm, double toCm) {
      std::vector<Sample> result;
      const auto          add = [&](double along, const Vec3& point) {
        if(result.empty() || along > result.back().alongCm)
          result.push_back({along, std::sqrt(double((point - position).quadLength()))});
        };
      if(line.size() == 1) {
        add(0, line.front());
        return result;
        }
      double along = 0;
      for(size_t i = 0; i + 1 < line.size() && along <= toCm; ++i) {
        const auto   edge    = line[i + 1] - line[i];
        const double squared = double(edge.quadLength());
        const double length  = std::sqrt(squared);
        const double from    = std::max(along, fromCm), to = std::min(along + length, toCm);
        const auto   at      = [&](double distance) {
          return length > 0 ? line[i] + edge * float(std::clamp((distance - along) / length, 0., 1.)) : line[i];
          };
        if(from <= to) {
          add(from, at(from));
          if(squared > 0) {
            const auto   delta = position - line[i];
            const double foot  = along + (double(delta.x) * edge.x + double(delta.y) * edge.y +
                                          double(delta.z) * edge.z) / squared * length;
            if(foot > from && foot < to)
              add(foot, at(foot));
            }
          add(to, at(to));
          }
        along += length;
        }
      return result;
      }

    static double windowProgress(const std::vector<Vec3>& line, const Vec3& position,
                                 double fromCm, double toCm, double floorCm) {
      if(line.empty())
        return floorCm;
      double length = 0;
      for(size_t i = 0; i + 1 < line.size(); ++i)
        length += std::sqrt(double((line[i + 1] - line[i]).quadLength()));
      const auto    sampled = samples(line, position, fromCm, toCm);
      const Sample* best    = nullptr;
      for(size_t k = 0; k < sampled.size(); ++k) {
        const auto& sample = sampled[k];
        const bool  left   = k == 0 || sample.distanceCm <= sampled[k - 1].distanceCm;
        const bool  right  = k + 1 < sampled.size() ? sample.distanceCm <= sampled[k + 1].distanceCm
                                                    : sample.alongCm >= length - .01;
        if(left && right && (best == nullptr || sample.distanceCm < best->distanceCm))
          best = &sample;
        }
      return best == nullptr ? floorCm : std::max(floorCm, best->alongCm);
      }

    static Vec3 pointAt(const std::vector<Vec3>& line, double distance) {
      if(line.empty())
        return {};
      for(size_t i = 0; i + 1 < line.size(); ++i) {
        const auto   edge   = line[i + 1] - line[i];
        const double length = double(edge.length());
        if(length > 0 && distance < length)
          return line[i] + edge * float(distance / length);
        distance -= length;
        }
      return line.back();
      }

    static bool catchUp(const std::vector<Vec3>& line, const Vec3& position, double& progressCm,
                        const PassageCheck& passage) {
      if(!passage || line.size() < 2)
        return false;
      const auto   whole   = project(line, position);
      const double current = double((pointAt(line, progressCm) - position).length());
      if(whole.alongCm <= progressCm + 1. || whole.distanceCm + 1. >= current)
        return false;
      if(passage(position, whole.point) != Passage::Free)
        return false;
      progressCm = whole.alongCm;
      return true;
      }

    struct Search final {
      std::vector<double> distance;
      std::vector<size_t> previous;
      };
    using Seeds = std::vector<std::pair<size_t, double>>;

    Search search(const Seeds& seeds, const std::vector<uint8_t>* allowed,
                  bool majorOnly, double limit = std::numeric_limits<double>::infinity()) const {
      Search result;
      result.distance.assign(graphNodes.size(), std::numeric_limits<double>::infinity());
      result.previous.assign(graphNodes.size(), invalid);
      using Entry = std::pair<double, size_t>;
      std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> queue;
      for(const auto& seed : seeds) {
        if(seed.first >= graphNodes.size() || seed.second > limit || seed.second >= result.distance[seed.first])
          continue;
        result.distance[seed.first] = seed.second;
        queue.push({seed.second, seed.first});
        }
      while(!queue.empty()) {
        const auto current = queue.top();
        queue.pop();
        if(current.first != result.distance[current.second])
          continue;
        for(size_t id : adjacency[current.second]) {
          const auto& edge = graphEdges[id];
          if((majorOnly && !edge.major) || (allowed != nullptr && !(*allowed)[id]))
            continue;
          const size_t next     = other(id, current.second);
          const double distance = current.first + double(edge.lengthCm);
          if(distance > limit || distance >= result.distance[next])
            continue;
          result.distance[next] = distance;
          result.previous[next] = id;
          queue.push({distance, next});
          }
        }
      return result;
      }

    void learnNeighborhood(Knowledge& knowledge, const std::vector<size_t>& centers) const {
      Seeds seeds;
      for(size_t node : centers)
        if(node < graphNodes.size())
          seeds.push_back({node, 0});
      const auto found = search(seeds, nullptr, false, neighborhoodCm);
      for(size_t i = 0; i < graphNodes.size(); ++i)
        if(std::isfinite(found.distance[i]))
          knowledge.nodes[i] = 1;
      for(size_t i = 0; i < graphEdges.size(); ++i) {
        const auto& edge = graphEdges[i];
        if(std::isfinite(found.distance[edge.a]) && std::isfinite(found.distance[edge.b]))
          knowledge.edges[i] = 1;
        }
      }

    void learnPath(Knowledge& knowledge, const Search& found, size_t end) const {
      if(end >= graphNodes.size() || !std::isfinite(found.distance[end]))
        return;
      knowledge.nodes[end] = 1;
      while(found.previous[end] != invalid) {
        const size_t id    = found.previous[end];
        knowledge.edges[id] = 1;
        end                 = other(id, end);
        knowledge.nodes[end] = 1;
        }
      }

    void learnMajor(Knowledge& knowledge, const std::vector<uint8_t>& neighborhood, size_t spawn) const {
      Seeds seeds;
      for(size_t i = 0; i < graphNodes.size(); ++i)
        if(neighborhood[i])
          seeds.push_back({i, 0});
      if(seeds.empty() && spawn < graphNodes.size())
        seeds.push_back({spawn, 0});
      const auto found = search(seeds, nullptr, false, majorRangeCm);
      for(size_t i = 0; i < graphNodes.size(); ++i)
        if(majorNodes[i] && std::isfinite(found.distance[i]))
          knowledge.nodes[i] = 1;
      for(size_t i = 0; i < graphEdges.size(); ++i) {
        const auto& edge = graphEdges[i];
        if(edge.major && std::isfinite(found.distance[edge.a]) && std::isfinite(found.distance[edge.b]))
          knowledge.edges[i] = 1;
        }
      }

    void validate(const Knowledge& knowledge) const {
      if(knowledge.nodes.size() != graphNodes.size() || knowledge.edges.size() != graphEdges.size())
        throw std::invalid_argument("BaselineKnownRoads: knowledge belongs to another graph");
      }

    size_t other(size_t edge, size_t node) const {
      const auto& e = graphEdges[edge];
      return e.a == node ? e.b : e.a;
      }

    std::vector<Node>                graphNodes;
    std::vector<Edge>                graphEdges;
    std::vector<std::vector<size_t>> adjacency;
    std::vector<uint8_t>             majorNodes;
  };

// ============================================================================
// Parity Comparison Helpers
// ============================================================================

void expectKnowledgeEqual(const KnownRoads::Knowledge& actual,
                           const KnownRoads::Knowledge& expected,
                           const char* ctx) {
  require(actual.stranger == expected.stranger, ctx);
  require(actual.nodes == expected.nodes, ctx);
  require(actual.edges == expected.edges, ctx);
  }

void expectPathEqual(const KnownRoads::Path& actual,
                     const KnownRoads::Path& expected,
                     const char* ctx) {
  require(actual.nodes == expected.nodes, ctx);
  require(actual.edges == expected.edges, ctx);
  requireNearD(actual.lengthCm, expected.lengthCm, 1e-9, ctx);
  requireNearD(actual.remainingCm, expected.remainingCm, 1e-9, ctx);
  requireNearD(actual.startOffsetCm, expected.startOffsetCm, 1e-9, ctx);
  requireNearF(actual.direction.x, expected.direction.x, 1e-6f, ctx);
  requireNearF(actual.direction.y, expected.direction.y, 1e-6f, ctx);
  requireNearF(actual.direction.z, expected.direction.z, 1e-6f, ctx);
  require(actual.goalInKnown == expected.goalInKnown, ctx);
  require(actual.startSkipped == expected.startSkipped, ctx);
  require(actual.startFallback == expected.startFallback, ctx);
  require(actual.startDeparture == expected.startDeparture, ctx);
  }

void expectGuidanceEqual(const KnownRoads::Guidance& actual,
                         const BaselineKnownRoads::Guidance& expected,
                         const char* ctx) {
  expectPathEqual(actual.route, expected.route, ctx);
  require(actual.polyline == expected.polyline, ctx);
  require(actual.goal == expected.goal, ctx);
  requireNearF(actual.carrot.x, expected.carrot.x, 1e-2f, ctx);
  requireNearF(actual.carrot.y, expected.carrot.y, 1e-2f, ctx);
  requireNearF(actual.carrot.z, expected.carrot.z, 1e-2f, ctx);
  requireNearD(actual.progressCm, expected.progressCm, 1e-9, ctx);
  requireNearD(actual.knownLengthCm, expected.knownLengthCm, 1e-9, ctx);
  requireNearD(actual.remainingKnownCm, expected.remainingKnownCm, 1e-9, ctx);
  require(actual.initialized == expected.initialized, ctx);
  require(actual.beyondKnown == expected.beyondKnown, ctx);
  require(actual.rebuilt == expected.rebuilt, ctx);
  require(actual.caughtUp == expected.caughtUp, ctx);
  require(actual.projectionRejected == expected.projectionRejected, ctx);
  }

// ============================================================================
// Synthetic Graphs & Wall Callables
// ============================================================================

struct GraphPair final {
  KnownRoads         opt;
  BaselineKnownRoads base;

  GraphPair(std::vector<KnownRoads::Node> nodes, std::vector<KnownRoads::Edge> edges)
    : opt(nodes, edges), base(std::move(nodes), std::move(edges)) {}
  };

struct WallSegment final {
  float               x0 = 0.f, z0 = 0.f, x1 = 0.f, z1 = 0.f;
  KnownRoads::Passage elsewhere = KnownRoads::Passage::Free;
  mutable int         calls     = 0;

  KnownRoads::Passage operator()(const Vec3& a, const Vec3& b) const {
    ++calls;
    const auto side = [](float ax, float az, float bx, float bz, float px, float pz) {
      return (bx - ax) * (pz - az) - (bz - az) * (px - ax);
      };
    const float d1 = side(x0, z0, x1, z1, a.x, a.z);
    const float d2 = side(x0, z0, x1, z1, b.x, b.z);
    const float d3 = side(a.x, a.z, b.x, b.z, x0, z0);
    const float d4 = side(a.x, a.z, b.x, b.z, x1, z1);
    if(((d1 > 0.f && d2 < 0.f) || (d1 < 0.f && d2 > 0.f)) &&
       ((d3 > 0.f && d4 < 0.f) || (d3 < 0.f && d4 > 0.f)))
      return KnownRoads::Passage::Closed;
    return elsewhere;
    }
  };

GraphPair makeGridGraph(size_t rows, size_t cols, float spacingCm = 1200.f) {
  std::vector<KnownRoads::Node> nodes;
  std::vector<KnownRoads::Edge> edges;
  nodes.reserve(rows * cols);
  for(size_t r = 0; r < rows; ++r) {
    for(size_t c = 0; c < cols; ++c) {
      const float x = float(c) * spacingCm;
      const float y = ((r + c) % 5 == 0) ? 120.f : 0.f;
      const float z = float(r) * spacingCm;
      nodes.push_back({"g_" + std::to_string(r) + "_" + std::to_string(c), {x, y, z}});
      }
    }
  for(size_t r = 0; r < rows; ++r) {
    for(size_t c = 0; c < cols; ++c) {
      const size_t id = r * cols + c;
      if(c + 1 < cols) {
        const size_t right = id + 1;
        const float  len   = (nodes[right].position - nodes[id].position).length();
        const bool   major = (r % 4 == 0);
        edges.push_back({id, right, len, major});
        }
      if(r + 1 < rows) {
        const size_t down  = id + cols;
        const float  len   = (nodes[down].position - nodes[id].position).length();
        const bool   major = (c % 4 == 0);
        edges.push_back({id, down, len, major});
        }
      }
    }
  return GraphPair(std::move(nodes), std::move(edges));
  }

GraphPair makeSnakeRouteGraph(size_t nodeCount, float stepCm = 500.f) {
  std::vector<KnownRoads::Node> nodes;
  std::vector<KnownRoads::Edge> edges;
  nodes.reserve(nodeCount);
  for(size_t i = 0; i < nodeCount; ++i) {
    const float x = float(i) * stepCm;
    const float z = std::sin(float(i) * 0.25f) * 350.f;
    nodes.push_back({"s_" + std::to_string(i), {x, 0.f, z}});
    if(i > 0) {
      const float len = (nodes[i].position - nodes[i - 1].position).length();
      edges.push_back({i - 1, i, len, true});
      }
    }
  return GraphPair(std::move(nodes), std::move(edges));
  }

KnownRoads::Knowledge makeAllKnown(size_t nodeCount, size_t edgeCount) {
  return KnownRoads::Knowledge{
    std::vector<uint8_t>(nodeCount, 1),
    std::vector<uint8_t>(edgeCount, 1),
    false
    };
  }

struct Rng64 final {
  uint64_t state;
  explicit Rng64(uint64_t seed) : state(seed) {}

  uint64_t nextU64() {
    uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
    z          = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z          = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
    }

  size_t nextIndex(size_t bound) {
    return size_t(nextU64() % uint64_t(bound));
    }

  double nextUnit() {
    return double(nextU64() >> 11) * (1.0 / double(1ULL << 53));
    }

  float nextRange(float lo, float hi) {
    return lo + float(nextUnit()) * (hi - lo);
    }
  };

// ============================================================================
// 1. Allocation Accounting Tests
// ============================================================================

void testAllocAccounting() {
  // A) Steady-state updateGuidance() 0-allocs (without & with SBO PassageCheck, beyondKnown, copy-ctor)
  {
    const auto       pair      = makeSnakeRouteGraph(128, 500.f);
    const auto       knowledge = makeAllKnown(pair.opt.nodes().size(), pair.opt.edges().size());
    const Vec3       goal{128.f * 500.f + 1200.f, 0.f, 0.f};
    WallSegment      wall{-1e6f, -1e6f, -1e6f, -1e6f, KnownRoads::Passage::Free};
    const KnownRoads::PassageCheck checkRef    = std::cref(wall);
    const KnownRoads::PassageCheck checkLambda = [&wall](const Vec3& a, const Vec3& b) {
      return wall(a, b);
      };

    KnownRoads::Guidance g;
    pair.opt.updateGuidance(knowledge, {100.f, 0.f, 0.f}, goal, g);
    require(g.rebuilt && !g.beyondKnown, "alloc steady setup must build initial route");

    // 1. Steady-state ticks without PassageCheck
    for(int step = 1; step <= 8; ++step) {
      const Vec3 pos{float(step) * 320.f, 0.f, 40.f};
      uint64_t   cnt = 0, bytes = 0;
      {
        ScopedAllocCounter c(cnt, bytes);
        pair.opt.updateGuidance(knowledge, pos, goal, g);
      }
      require(!g.rebuilt && !g.beyondKnown, "steady-state tick must not rebuild");
      if(kCanCountAllocs)
        require(cnt == 0 && bytes == 0, "steady-state updateGuidance without PassageCheck must do 0 allocs");
      }

    // 2. Steady-state ticks with SBO-sized PassageCheck (std::cref and pointer-capturing lambda)
    {
      uint64_t cnt = 0, bytes = 0;
      {
        ScopedAllocCounter c(cnt, bytes);
        pair.opt.updateGuidance(knowledge, {3000.f, 0.f, 30.f}, goal, g, checkRef);
      }
      require(!g.rebuilt, "checkRef steady tick must not rebuild");
      if(kCanCountAllocs)
        require(cnt == 0 && bytes == 0, "steady-state updateGuidance with checkRef must do 0 allocs");
    }
    {
      uint64_t cnt = 0, bytes = 0;
      {
        ScopedAllocCounter c(cnt, bytes);
        pair.opt.updateGuidance(knowledge, {3200.f, 0.f, -20.f}, goal, g, checkLambda);
      }
      require(!g.rebuilt, "checkLambda steady tick must not rebuild");
      if(kCanCountAllocs)
        require(cnt == 0 && bytes == 0, "steady-state updateGuidance with checkLambda must do 0 allocs");
    }
    {
      uint64_t cnt = 0, bytes = 0;
      {
        ScopedAllocCounter c(cnt, bytes);
        pair.opt.updateGuidance(knowledge, {3400.f, 0.f, 15.f}, goal, g, std::cref(wall));
      }
      if(kCanCountAllocs)
        require(cnt == 0 && bytes == 0, "steady-state updateGuidance with inline std::cref must do 0 allocs");
    }

    // 3. Steady-state ticks after Guidance copy-construction (cache rebuilt into pre-reserved capacity)
    {
      KnownRoads::Guidance copied(g);
      require(copied.polyline.data() != g.polyline.data(), "copied Guidance must have distinct polyline buffer");
      uint64_t cnt1 = 0, bytes1 = 0;
      {
        ScopedAllocCounter c(cnt1, bytes1);
        pair.opt.updateGuidance(knowledge, {3600.f, 0.f, 10.f}, goal, copied, checkRef);
      }
      require(!copied.rebuilt, "copied Guidance tick must not rebuild route");
      if(kCanCountAllocs)
        require(cnt1 == 0 && bytes1 == 0,
                "first steady-state tick after Guidance copy-construction must rebuild cache with 0 allocs");

      uint64_t cnt2 = 0, bytes2 = 0;
      {
        ScopedAllocCounter c(cnt2, bytes2);
        pair.opt.updateGuidance(knowledge, {3850.f, 0.f, 5.f}, goal, copied, checkRef);
      }
      if(kCanCountAllocs)
        require(cnt2 == 0 && bytes2 == 0, "subsequent ticks on copied Guidance must do 0 allocs");
    }

    // 4. Steady-state ticks with catchUp triggered
    {
      const GraphPair hairpin(
          {{"a", {0.f, 0.f, 0.f}},
           {"b", {2000.f, 0.f, 0.f}},
           {"c", {2000.f, 0.f, 1000.f}},
           {"e", {-2000.f, 0.f, 1000.f}}},
          {{0, 1, 2000.f, true}, {1, 2, 1000.f, true}, {2, 3, 4000.f, true}});
      const auto           hKnown = makeAllKnown(4, 3);
      KnownRoads::Guidance hGuide;
      const Vec3           hGoal{-2500.f, 0.f, 1000.f};
      hairpin.opt.updateGuidance(hKnown, {0.f, 0.f, 100.f}, hGoal, hGuide, checkRef);
      hairpin.opt.updateGuidance(hKnown, {300.f, 0.f, 100.f}, hGoal, hGuide, checkRef);
      uint64_t cnt = 0, bytes = 0;
      {
        ScopedAllocCounter c(cnt, bytes);
        hairpin.opt.updateGuidance(hKnown, {300.f, 0.f, 700.f}, hGoal, hGuide, checkRef);
      }
      require(!hGuide.rebuilt && hGuide.caughtUp, "catch-up tick must trigger caughtUp");
      if(kCanCountAllocs)
        require(cnt == 0 && bytes == 0, "catch-up steady-state tick must do 0 allocs");
    }

    // 5. Transition into beyondKnown == true and ticks after beyondKnown == true
    for(size_t idx = 10; idx < 128; ++idx) {
      pair.opt.updateGuidance(knowledge, pair.opt.nodes()[idx].position, goal, g, checkRef);
      if(g.beyondKnown)
        break;
      }
    require(g.beyondKnown, "walk to end of 128-node route must enter beyondKnown");
    for(int step = 0; step < 4; ++step) {
      const Vec3 pos = pair.opt.nodes().back().position + Vec3{float(step) * 150.f, 0.f, 0.f};
      uint64_t   cnt = 0, bytes = 0;
      {
        ScopedAllocCounter c(cnt, bytes);
        pair.opt.updateGuidance(knowledge, pos, goal, g, checkRef);
      }
      require(g.beyondKnown && !g.rebuilt, "ticks after beyondKnown must stay beyondKnown without rebuild");
      if(kCanCountAllocs)
        require(cnt == 0 && bytes == 0, "ticks after beyondKnown == true must do 0 allocs");
      }
  }

  // B) Single-node and empty graphs steady-state 0-allocs
  {
    const GraphPair single({{"only", {100.f, 0.f, 200.f}}}, {});
    const auto      singleKnown = makeAllKnown(1, 0);
    KnownRoads::Guidance sg;
    single.opt.updateGuidance(singleKnown, {100.f, 0.f, 200.f}, {5000.f, 0.f, 200.f}, sg);
    require(sg.rebuilt && sg.beyondKnown, "single-node graph initializes and hands off");
    {
      uint64_t cnt = 0, bytes = 0;
      {
        ScopedAllocCounter c(cnt, bytes);
        single.opt.updateGuidance(singleKnown, {200.f, 0.f, 200.f}, {5000.f, 0.f, 200.f}, sg);
      }
      if(kCanCountAllocs)
        require(cnt == 0 && bytes == 0, "single-node graph steady-state tick must do 0 allocs");
    }

    const GraphPair      empty({}, {});
    const auto           emptyKnown = makeAllKnown(0, 0);
    KnownRoads::Guidance eg;
    empty.opt.updateGuidance(emptyKnown, {0.f, 0.f, 0.f}, {300.f, 0.f, 400.f}, eg);
    require(eg.rebuilt && eg.beyondKnown, "empty graph initializes and hands off");
    {
      uint64_t cnt = 0, bytes = 0;
      {
        ScopedAllocCounter c(cnt, bytes);
        empty.opt.updateGuidance(emptyKnown, {100.f, 0.f, 0.f}, {300.f, 0.f, 400.f}, eg);
      }
      if(kCanCountAllocs)
        require(cnt == 0 && bytes == 0, "empty graph steady-state tick must do 0 allocs");
    }
  }

  // C) 512-node graph: path() candidate selection, build(), add(), and repeated deviation rebuilds
  {
    const auto pair      = makeGridGraph(16, 32, 1200.f);
    const auto allKnown  = makeAllKnown(pair.opt.nodes().size(), pair.opt.edges().size());
    const Vec3 startPos  = pair.opt.nodes()[0].position + Vec3{10.f, 0.f, 10.f};
    const Vec3 goalPos   = pair.opt.nodes()[511].position;

    // 1. path() candidate selection with non-closing PassageCheck vs {}
    WallSegment noWall{-1e6f, -1e6f, -1e6f, -1e6f, KnownRoads::Passage::Unknown};
    const KnownRoads::PassageCheck nonClosing = std::cref(noWall);
    uint64_t pathPlainCnt = 0, pathPlainBytes = 0;
    uint64_t pathCheckCnt = 0, pathCheckBytes = 0;
    KnownRoads::Path pPlain;
    KnownRoads::Path pCheck;
    {
      ScopedAllocCounter c(pathPlainCnt, pathPlainBytes);
      pPlain = pair.opt.path(allKnown, startPos, goalPos, {});
    }
    {
      ScopedAllocCounter c(pathCheckCnt, pathCheckBytes);
      pCheck = pair.opt.path(allKnown, startPos, goalPos, nonClosing);
    }
    doNotOptimize(pPlain);
    doNotOptimize(pCheck);
    require(!pPlain.nodes.empty() && pPlain.nodes == pCheck.nodes, "non-closing path must match plain path");
    if(kCanCountAllocs)
      require(pathCheckCnt == pathPlainCnt && pathCheckBytes == pathPlainBytes,
              "path() with non-closing PassageCheck must match plain path() allocCount and bytes");

    // 2. path() with wall-closing PassageCheck selecting fallback chosenStart
    const Vec3 walledStart{1200.f, 0.f, 2000.f};
    WallSegment wallAt2100{-500.f, 2100.f, 5000.f, 2100.f, KnownRoads::Passage::Unknown};
    const KnownRoads::PassageCheck closingPartial = std::cref(wallAt2100);
    uint64_t walledCnt = 0, walledBytes = 0;
    KnownRoads::Path pWalled;
    {
      ScopedAllocCounter c(walledCnt, walledBytes);
      pWalled = pair.opt.path(allKnown, walledStart, goalPos, closingPartial, 100);
    }
    require(!pWalled.nodes.empty() && pWalled.startSkipped > 0 && !pWalled.startFallback,
            "partial wall must skip closer nodes and pick fallback candidate");
    const size_t chosenStart = pWalled.nodes.front();
    uint64_t directCnt = 0, directBytes = 0;
    KnownRoads::Path pDirect;
    {
      ScopedAllocCounter c(directCnt, directBytes);
      pDirect = pair.opt.path(allKnown, pair.opt.nodes()[chosenStart].position, goalPos, {}, KnownRoads::invalid);
    }
    require(!pDirect.nodes.empty() && pDirect.nodes.front() == chosenStart,
            "direct path from chosenStart must start at chosenStart");
    if(kCanCountAllocs)
      require(walledCnt == directCnt && walledBytes == directBytes,
              "path() with wall-closing PassageCheck must have 0 candidate-selection allocs vs direct start");

    // Also test all 32 candidates closed -> departure node selected
    WallSegment allClosedWall{-1e6f, -1e6f, -1e6f, -1e6f, KnownRoads::Passage::Closed};
    const KnownRoads::PassageCheck closingAll = std::cref(allClosedWall);
    const size_t departureNode = 73;
    uint64_t depCnt = 0, depBytes = 0;
    KnownRoads::Path pDep;
    {
      ScopedAllocCounter c(depCnt, depBytes);
      pDep = pair.opt.path(allKnown, walledStart, goalPos, closingAll, departureNode);
    }
    require(pDep.startFallback && pDep.startDeparture && !pDep.nodes.empty() && pDep.nodes.front() == departureNode,
            "all-closed candidates must select departure node");
    uint64_t depDirectCnt = 0, depDirectBytes = 0;
    KnownRoads::Path pDepDirect;
    {
      ScopedAllocCounter c(depDirectCnt, depDirectBytes);
      pDepDirect = pair.opt.path(allKnown, pair.opt.nodes()[departureNode].position, goalPos, {}, KnownRoads::invalid);
    }
    require(pDepDirect.nodes.front() == departureNode, "direct departure path must start at departureNode");
    if(kCanCountAllocs)
      require(depCnt == depDirectCnt && depBytes == depDirectBytes,
              "path() selecting departure must match direct path allocCount and bytes");

    // 3. build() on 512-node graph with 16-node routine: allocCount <= 16
    const std::vector<size_t> routine16 = {
      0, 35, 70, 105, 140, 175, 210, 245, 280, 315, 350, 385, 420, 455, 490, 511
      };
    uint64_t buildCnt = 0, buildBytes = 0;
    KnownRoads::Knowledge built;
    {
      ScopedAllocCounter c(buildCnt, buildBytes);
      built = pair.opt.build(routine16, pair.opt.nodes()[0].position);
    }
    doNotOptimize(built);
    if(kCanCountAllocs)
      require(buildCnt <= 16 && buildBytes > 0,
              "build() on 512-node graph with 16-node routine must use <= 16 allocations");

    // 4. add() on 512-node graph: allocCount <= 12
    KnownRoads::Knowledge stranger = pair.opt.build({}, pair.opt.nodes()[0].position);
    uint64_t addCnt = 0, addBytes = 0;
    bool added = false;
    {
      ScopedAllocCounter c(addCnt, addBytes);
      added = pair.opt.add(stranger, {511});
    }
    require(added, "add() on connected 512-node graph must succeed");
    if(kCanCountAllocs)
      require(addCnt <= 12 && addBytes > 0, "add() on 512-node graph must use <= 12 allocations");

    // 5. Repeated deviation rebuilds on the same Guidance reuse vector capacities
    KnownRoads::Guidance reuseG;
    // Initial long route (~46 nodes across the 16x32 grid)
    pair.opt.updateGuidance(allKnown, pair.opt.nodes()[0].position, goalPos, reuseG);
    const size_t initialCapNodes = reuseG.route.nodes.capacity();
    const size_t initialCapEdges = reuseG.route.edges.capacity();
    const size_t initialCapPoly  = reuseG.polyline.capacity();
    const size_t initialCapSegs  = reuseG.segmentCache.segments.capacity();
    const size_t initialCapArcD  = reuseG.segmentCache.endArcD.capacity();
    const size_t initialCapArcF  = reuseG.segmentCache.endArcF.capacity();
    require(initialCapNodes >= 40, "initial grid route should have >= 40 nodes");

    // Deviate >8 m near node 10*32 + 10 (shorter route ~16 nodes <= previous capacity)
    const Vec3 deviatePos1 = pair.opt.nodes()[10 * 32 + 10].position + Vec3{0.f, 2000.f, 0.f};
    uint64_t reuseRebuildCnt = 0, reuseRebuildBytes = 0;
    {
      ScopedAllocCounter c(reuseRebuildCnt, reuseRebuildBytes);
      pair.opt.updateGuidance(allKnown, deviatePos1, goalPos, reuseG);
    }
    require(reuseG.rebuilt && reuseG.route.nodes.size() <= initialCapNodes,
            "deviation must trigger shorter rebuild within existing capacity");
    require(reuseG.route.nodes.capacity() >= initialCapNodes &&
            reuseG.route.edges.capacity() >= initialCapEdges &&
            reuseG.polyline.capacity() >= initialCapPoly &&
            reuseG.segmentCache.segments.capacity() >= initialCapSegs &&
            reuseG.segmentCache.endArcD.capacity() >= initialCapArcD &&
            reuseG.segmentCache.endArcF.capacity() >= initialCapArcF,
            "deviation rebuild must preserve vector capacities");

    KnownRoads::Guidance freshG;
    uint64_t freshRebuildCnt = 0, freshRebuildBytes = 0;
    {
      ScopedAllocCounter c(freshRebuildCnt, freshRebuildBytes);
      pair.opt.updateGuidance(allKnown, deviatePos1, goalPos, freshG);
    }
    doNotOptimize(freshG);
    if(kCanCountAllocs)
      require(reuseRebuildCnt < freshRebuildCnt && (freshRebuildCnt - reuseRebuildCnt) >= 6 &&
                  reuseRebuildBytes < freshRebuildBytes,
              "reused Guidance deviation rebuild must allocate fewer times and bytes than fresh Guidance rebuild");

    // Second shorter deviation rebuild on the same Guidance
    const Vec3 deviatePos2 = pair.opt.nodes()[12 * 32 + 16].position + Vec3{0.f, 2000.f, 0.f};
    uint64_t reuseRebuild2Cnt = 0, reuseRebuild2Bytes = 0;
    {
      ScopedAllocCounter c(reuseRebuild2Cnt, reuseRebuild2Bytes);
      pair.opt.updateGuidance(allKnown, deviatePos2, goalPos, reuseG);
    }
    require(reuseG.rebuilt, "second deviation must rebuild");
    KnownRoads::Guidance freshG2;
    uint64_t freshRebuild2Cnt = 0, freshRebuild2Bytes = 0;
    {
      ScopedAllocCounter c(freshRebuild2Cnt, freshRebuild2Bytes);
      pair.opt.updateGuidance(allKnown, deviatePos2, goalPos, freshG2);
    }
    if(kCanCountAllocs)
      require(reuseRebuild2Cnt < freshRebuild2Cnt && reuseRebuild2Bytes < freshRebuild2Bytes,
              "second reused Guidance deviation rebuild must allocate fewer times and bytes than fresh rebuild");
  }
  }

// ============================================================================
// 2. Deterministic Parity Oracle Scenarios
// ============================================================================

void runGuidanceSequenceParity(const GraphPair& pair,
                               const KnownRoads::Knowledge& knowledge,
                               const std::vector<Vec3>& positions,
                               const Vec3& goal,
                               const KnownRoads::PassageCheck& passage,
                               const char* label) {
  KnownRoads::Guidance         gOpt;
  BaselineKnownRoads::Guidance gBase;
  for(size_t i = 0; i < positions.size(); ++i) {
    pair.opt.updateGuidance(knowledge, positions[i], goal, gOpt, passage);
    pair.base.updateGuidance(knowledge, positions[i], goal, gBase, passage);
    expectGuidanceEqual(gOpt, gBase, label);
    }
  }

void testParityDeterministicCases() {
  // 1. Wide U-turn & tight 6 m standing hairpin
  {
    const GraphPair wide(
        {{"a", {0.f, 0.f, 0.f}},
         {"b", {2000.f, 0.f, 0.f}},
         {"c", {2000.f, 0.f, 1000.f}},
         {"e", {-2000.f, 0.f, 1000.f}}},
        {{0, 1, 2000.f, true}, {1, 2, 1000.f, true}, {2, 3, 4000.f, true}});
    const auto all  = makeAllKnown(4, 3);
    const Vec3 goal{-2500.f, 0.f, 1000.f};

    std::vector<Vec3> walk = {
      {0.f, 0.f, 100.f}, {300.f, 0.f, 700.f}, {300.f, 0.f, 100.f},
      {800.f, 0.f, 50.f}, {1400.f, 0.f, -30.f}, {1950.f, 0.f, 0.f},
      {2050.f, 0.f, 300.f}, {1980.f, 0.f, 700.f}, {1700.f, 0.f, 1000.f},
      {1200.f, 0.f, 950.f}, {600.f, 0.f, 1050.f}, {-1500.f, 0.f, 1000.f},
      {-2100.f, 0.f, 1000.f}, {-2500.f, 0.f, 1000.f}
      };
    runGuidanceSequenceParity(wide, all, walk, goal, {}, "wide hairpin parity");

    const GraphPair tight(
        {{"a", {0.f, 0.f, 0.f}},
         {"b", {1000.f, 0.f, 0.f}},
         {"c", {1000.f, 0.f, 600.f}},
         {"e", {-2000.f, 0.f, 600.f}}},
        {{0, 1, 1000.f, true}, {1, 2, 600.f, true}, {2, 3, 3000.f, true}});
    std::vector<Vec3> standWalk = {{0.f, 0.f, 50.f}, {300.f, 0.f, 100.f}, {700.f, 0.f, 100.f}};
    for(int i = 0; i < 15; ++i)
      standWalk.push_back({700.f, 0.f, 500.f});
    runGuidanceSequenceParity(tight, all, standWalk, {-2500.f, 0.f, 600.f}, {}, "tight 6m hairpin parity");
  }

  // 2. Stacked XZ decks (y = 0 vs y = 1000)
  {
    const GraphPair stacked(
        {{"a", {0.f, 0.f, 0.f}},
         {"b", {2000.f, 0.f, 0.f}},
         {"c", {2000.f, 1000.f, 0.f}},
         {"d", {0.f, 1000.f, 0.f}},
         {"e", {0.f, 1000.f, 1500.f}}},
        {{0, 1, 2000.f, true}, {1, 2, 1000.f, true}, {2, 3, 2000.f, true}, {3, 4, 1500.f, true}});
    const auto all  = makeAllKnown(5, 4);
    const Vec3 goal{0.f, 1000.f, 2000.f};
    const std::vector<Vec3> walk = {
      {200.f, 0.f, 0.f}, {900.f, 0.f, 0.f}, {1600.f, 0.f, 50.f},
      {2000.f, 400.f, 0.f}, {2000.f, 950.f, 0.f}, {1500.f, 1000.f, 0.f},
      {800.f, 1000.f, -50.f}, {100.f, 1000.f, 100.f}, {0.f, 1000.f, 1100.f}
      };
    runGuidanceSequenceParity(stacked, all, walk, goal, {}, "stacked XZ decks parity");
  }

  // 3. Loop cuts (catchUp with Free, Closed, Unknown, and 1 cm boundary)
  {
    const GraphPair loop(
        {{"a", {0.f, 0.f, 0.f}},
         {"b", {2000.f, 0.f, 0.f}},
         {"c", {2000.f, 0.f, 1000.f}},
         {"e", {-2000.f, 0.f, 1000.f}}},
        {{0, 1, 2000.f, true}, {1, 2, 1000.f, true}, {2, 3, 4000.f, true}});
    const auto all  = makeAllKnown(4, 3);
    const Vec3 goal{-2500.f, 0.f, 1000.f};
    const std::vector<Vec3> walk = {
      {0.f, 0.f, 100.f}, {300.f, 0.f, 100.f}, {300.f, 0.f, 700.f},
      {200.f, 0.f, 800.f}, {-400.f, 0.f, 950.f}
      };

    WallSegment freeMem{-9000.f, 0.f, -9000.f, 0.f, KnownRoads::Passage::Free};
    WallSegment wallMem{-3000.f, 850.f, 1500.f, 850.f, KnownRoads::Passage::Free};
    WallSegment darkMem{-9000.f, 0.f, -9000.f, 0.f, KnownRoads::Passage::Unknown};
    runGuidanceSequenceParity(loop, all, walk, goal, std::cref(freeMem), "loop cut Free parity");
    runGuidanceSequenceParity(loop, all, walk, goal, std::cref(wallMem), "loop cut Closed parity");
    runGuidanceSequenceParity(loop, all, walk, goal, std::cref(darkMem), "loop cut Unknown parity");
  }

  // 4. Closed walls (startSkipped, startFallback, startDeparture, projectionRejected, >32 candidates)
  {
    std::vector<KnownRoads::Node> nodes;
    std::vector<KnownRoads::Edge> edges;
    for(size_t i = 0; i < 48; ++i) {
      nodes.push_back({"n" + std::to_string(i), {float(i) * 100.f, 0.f, 0.f}});
      if(i > 0)
        edges.push_back({i - 1, i, 100.f, true});
      }
    const GraphPair line48(std::move(nodes), std::move(edges));
    const auto      all = makeAllKnown(48, 47);

    // Wall blocks nodes 0..34 (x <= 3450), so all 32 closest candidates around x=1600 are closed,
    // even though nodes 35..47 are open!
    const auto wallFirst35 = [](const Vec3&, const Vec3& to) {
      return to.x <= 3450.f ? KnownRoads::Passage::Closed : KnownRoads::Passage::Unknown;
      };
    const auto wallFirst10 = [](const Vec3&, const Vec3& to) {
      return to.x <= 950.f ? KnownRoads::Passage::Closed : KnownRoads::Passage::Unknown;
      };

    // >32 closed candidates -> must NOT skip past startCandidates (32), must fallback
    {
      const Vec3 start{1500.f, 0.f, -500.f};
      const Vec3 goal{4700.f, 0.f, 0.f};
      const auto pOpt  = line48.opt.path(all, start, goal, wallFirst35, 40);
      const auto pBase = line48.base.path(all, start, goal, wallFirst35, 40);
      expectPathEqual(pOpt, pBase, ">32 closed candidates departure parity");
      require(pOpt.startFallback && pOpt.startDeparture && pOpt.nodes.front() == 40,
              ">32 closed candidates must fallback to departure");

      const auto pOptNoDep  = line48.opt.path(all, start, goal, wallFirst35, KnownRoads::invalid);
      const auto pBaseNoDep = line48.base.path(all, start, goal, wallFirst35, KnownRoads::invalid);
      expectPathEqual(pOptNoDep, pBaseNoDep, ">32 closed candidates no-departure parity");
      require(pOptNoDep.startFallback && !pOptNoDep.startDeparture && pOptNoDep.nodes.front() == 15,
              ">32 closed candidates without departure must fallback to closest node");
    }

    // startSkipped (closest 10 blocked around x=0 -> picks node 10)
    {
      const auto pOpt  = line48.opt.path(all, {0.f, 0.f, -200.f}, {4700.f, 0.f, 0.f}, wallFirst10);
      const auto pBase = line48.base.path(all, {0.f, 0.f, -200.f}, {4700.f, 0.f, 0.f}, wallFirst10);
      expectPathEqual(pOpt, pBase, "startSkipped parity");
      require(pOpt.startSkipped == 10 && !pOpt.startFallback && pOpt.nodes.front() == 10,
              "startSkipped must be 10");
    }

    // projectionRejected + startDeparture sequence
    {
      const GraphPair line3(
          {{"gate", {0.f, 0.f, 0.f}}, {"side", {1000.f, 0.f, 0.f}}, {"goal", {5000.f, 0.f, 0.f}}},
          {{0, 1, 1000.f, true}, {1, 2, 4000.f, true}});
      const auto  all3 = makeAllKnown(3, 2);
      WallSegment pocket{800.f, -200.f, 1500.f, -200.f, KnownRoads::Passage::Unknown};
      WallSegment allClosed{-9000.f, -100.f, 9000.f, -100.f, KnownRoads::Passage::Unknown};

      KnownRoads::Guidance         gOpt;
      BaselineKnownRoads::Guidance gBase;
      const Vec3                   end{5000.f, 0.f, 0.f};
      const Vec3                   actor{1000.f, 0.f, -500.f};
      line3.opt.updateGuidance(all3, actor, end, gOpt, std::cref(pocket));
      line3.base.updateGuidance(all3, actor, end, gBase, std::cref(pocket));
      expectGuidanceEqual(gOpt, gBase, "projectionRejected step 1 parity");
      require(gOpt.projectionRejected, "projectionRejected expected");

      line3.opt.updateGuidance(all3, actor, end, gOpt, std::cref(pocket));
      line3.base.updateGuidance(all3, actor, end, gBase, std::cref(pocket));
      expectGuidanceEqual(gOpt, gBase, "projectionRejected step 2 parity");

      // Deviate >8m with all candidates closed -> startDeparture
      line3.opt.updateGuidance(all3, {1000.f, 0.f, -900.f}, end, gOpt, std::cref(allClosed));
      line3.base.updateGuidance(all3, {1000.f, 0.f, -900.f}, end, gBase, std::cref(allClosed));
      expectGuidanceEqual(gOpt, gBase, "all-closed deviation startDeparture parity");
    }
  }

  // 5. Zero-length edges/segments (leading, consecutive middle, trailing, all-zero), single-node, empty
  {
    // Leading (0,1), middle (2,3,4), trailing (5,6,7) zero-length edges
    const GraphPair zeroSegs(
        {{"n0", {0.f, 0.f, 0.f}},
         {"n1", {0.f, 0.f, 0.f}},
         {"n2", {1000.f, 0.f, 0.f}},
         {"n3", {1000.f, 0.f, 0.f}},
         {"n4", {1000.f, 0.f, 0.f}},
         {"n5", {2500.f, 0.f, 0.f}},
         {"n6", {2500.f, 0.f, 0.f}},
         {"n7", {2500.f, 0.f, 0.f}}},
        {{0, 1, 0.f, true},
         {1, 2, 1000.f, true},
         {2, 3, 0.f, true},
         {3, 4, 0.f, true},
         {4, 5, 1500.f, true},
         {5, 6, 0.f, true},
         {6, 7, 0.f, true}});
    const auto allZeroSegs = makeAllKnown(8, 7);
    const Vec3 goal{3500.f, 0.f, 0.f};
    const std::vector<Vec3> walk = {
      {-100.f, 0.f, 0.f}, {0.f, 0.f, 0.f}, {400.f, 0.f, 50.f},
      {1000.f, 0.f, 0.f}, {1600.f, 0.f, -20.f}, {2200.f, 0.f, 0.f},
      {2600.f, 0.f, 0.f}, {2600.f, 0.f, 900.f}, {3200.f, 0.f, 0.f}
      };
    runGuidanceSequenceParity(zeroSegs, allZeroSegs, walk, goal, {}, "zero-length segments parity");

    // All-zero polyline (4 nodes at exact same coordinate)
    const GraphPair allZero(
        {{"z0", {100.f, 0.f, 200.f}},
         {"z1", {100.f, 0.f, 200.f}},
         {"z2", {100.f, 0.f, 200.f}},
         {"z3", {100.f, 0.f, 200.f}}},
        {{0, 1, 0.f, true}, {1, 2, 0.f, true}, {2, 3, 0.f, true}});
    runGuidanceSequenceParity(allZero, makeAllKnown(4, 3),
                              {{100.f, 0.f, 200.f}, {150.f, 0.f, 200.f}, {1000.f, 0.f, 200.f}},
                              {5000.f, 0.f, 200.f}, {}, "all-zero polyline parity");

    // Single-node graph (with self-loop) and empty graph
    const GraphPair single({{"only", {10.f, 20.f, 30.f}}}, {{0, 0, 0.f, true}});
    runGuidanceSequenceParity(single, makeAllKnown(1, 1),
                              {{10.f, 20.f, 30.f}, {300.f, 20.f, 30.f}},
                              {1000.f, 20.f, 30.f}, {}, "single-node parity");

    const GraphPair empty({}, {});
    runGuidanceSequenceParity(empty, makeAllKnown(0, 0),
                              {{0.f, 0.f, 0.f}, {200.f, 0.f, 0.f}},
                              {300.f, 0.f, 400.f}, {}, "empty graph parity");
  }

  // 6. External Guidance::polyline mutation (push_back, replacement, in-place interior edit) & Guidance{} reset
  {
    const auto pair      = makeSnakeRouteGraph(12, 500.f);
    const auto knowledge = makeAllKnown(pair.opt.nodes().size(), pair.opt.edges().size());
    const Vec3 goal{10000.f, 0.f, 0.f};

    KnownRoads::Guidance         gOpt;
    BaselineKnownRoads::Guidance gBase;
    pair.opt.updateGuidance(knowledge, {100.f, 0.f, 0.f}, goal, gOpt);
    pair.base.updateGuidance(knowledge, {100.f, 0.f, 0.f}, goal, gBase);
    expectGuidanceEqual(gOpt, gBase, "external mutation init parity");

    // a) In-place interior vertex edit while !beyondKnown (front & back unchanged, size & data unchanged)
    gOpt.polyline[3]  = gOpt.polyline[3] + Vec3{0.f, 0.f, 250.f};
    gBase.polyline[3] = gBase.polyline[3] + Vec3{0.f, 0.f, 250.f};
    for(const Vec3& p : {Vec3{500.f, 0.f, 100.f}, Vec3{950.f, 0.f, 150.f}, Vec3{1400.f, 0.f, 200.f}}) {
      pair.opt.updateGuidance(knowledge, p, goal, gOpt);
      pair.base.updateGuidance(knowledge, p, goal, gBase);
      expectGuidanceEqual(gOpt, gBase, "in-place interior edit !beyondKnown parity");
      }

    // b) push_back on polyline
    gOpt.polyline.push_back({6500.f, 0.f, 0.f});
    gBase.polyline.push_back({6500.f, 0.f, 0.f});
    for(const Vec3& p : {Vec3{1750.f, 0.f, 100.f}, Vec3{1800.f, 0.f, 100.f}}) {
      pair.opt.updateGuidance(knowledge, p, goal, gOpt);
      pair.base.updateGuidance(knowledge, p, goal, gBase);
      expectGuidanceEqual(gOpt, gBase, "polyline push_back parity");
      }

    // c) Replace entire polyline vector
    std::vector<Vec3> customLine = {
      {0.f, 0.f, 0.f}, {2000.f, 0.f, 0.f}, {4000.f, 0.f, 0.f}, {6000.f, 0.f, 0.f}
      };
    gOpt.polyline  = customLine;
    gBase.polyline = customLine;
    pair.opt.updateGuidance(knowledge, {2200.f, 0.f, 50.f}, goal, gOpt);
    pair.base.updateGuidance(knowledge, {2200.f, 0.f, 50.f}, goal, gBase);
    expectGuidanceEqual(gOpt, gBase, "polyline replacement parity");

    // d) Enter beyondKnown == true (walk in <= 500 cm steps within guidanceWindowCm), then in-place interior edits
    for(float x = 2700.f; x <= 5300.f; x += 500.f) {
      pair.opt.updateGuidance(knowledge, {x, 0.f, 0.f}, goal, gOpt);
      pair.base.updateGuidance(knowledge, {x, 0.f, 0.f}, goal, gBase);
      expectGuidanceEqual(gOpt, gBase, "walk toward beyondKnown parity");
      }
    pair.opt.updateGuidance(knowledge, {5300.f, 0.f, 0.f}, goal, gOpt);
    pair.base.updateGuidance(knowledge, {5300.f, 0.f, 0.f}, goal, gBase);
    expectGuidanceEqual(gOpt, gBase, "enter beyondKnown parity");
    require(gOpt.beyondKnown, "expected beyondKnown after reaching end of custom polyline");

    // Replace with a longer polyline & step forward so windowProgress scans edited interior
    std::vector<Vec3> editLine = {
      {0.f, 0.f, 0.f}, {2000.f, 0.f, 0.f}, {4000.f, 0.f, 0.f}, {6000.f, 0.f, 0.f}, {8000.f, 0.f, 0.f}
      };
    gOpt.polyline  = editLine;
    gBase.polyline = editLine;
    pair.opt.updateGuidance(knowledge, {5600.f, 0.f, 0.f}, goal, gOpt);
    pair.base.updateGuidance(knowledge, {5600.f, 0.f, 0.f}, goal, gBase);
    expectGuidanceEqual(gOpt, gBase, "beyondKnown polyline resize parity");
    gOpt.polyline[2]  = {4000.f, 0.f, 300.f};
    gBase.polyline[2] = {4000.f, 0.f, 300.f};
    pair.opt.updateGuidance(knowledge, {5800.f, 0.f, 100.f}, goal, gOpt);
    pair.base.updateGuidance(knowledge, {5800.f, 0.f, 100.f}, goal, gBase);
    expectGuidanceEqual(gOpt, gBase, "in-place interior edit while beyondKnown parity");

    // Gate 2 Challenger regression 1: in-place interior edit strictly before i0 while beyondKnown == true
    gOpt.polyline[1]  = {2000.f, 0.f, 1500.f};
    gBase.polyline[1] = {2000.f, 0.f, 1500.f};
    for(const Vec3& p : {Vec3{5100.f, 0.f, 0.f}, Vec3{5700.f, 0.f, 0.f}}) {
      pair.opt.updateGuidance(knowledge, p, goal, gOpt);
      pair.base.updateGuidance(knowledge, p, goal, gBase);
      expectGuidanceEqual(gOpt, gBase, "in-place interior edit strictly before i0 while beyondKnown parity");
      }

    // Gate 2 Challenger regression 2: in-place interior edit strictly after toCm while beyondKnown == true
    {
      const auto                   shortPair = makeSnakeRouteGraph(5, 500.f);
      const auto                   shortKnown = makeAllKnown(shortPair.opt.nodes().size(), shortPair.opt.edges().size());
      KnownRoads::Guidance         gTailOpt;
      BaselineKnownRoads::Guidance gTailBase;
      for(size_t i = 0; i < shortPair.opt.nodes().size(); ++i) {
        const Vec3 p = shortPair.opt.nodes()[i].position;
        shortPair.opt.updateGuidance(shortKnown, p, goal, gTailOpt);
        shortPair.base.updateGuidance(shortKnown, p, goal, gTailBase);
        expectGuidanceEqual(gTailOpt, gTailBase, "short route beyondKnown setup parity");
        }
      require(gTailOpt.beyondKnown, "short route must enter beyondKnown near progressCm ~ 2022");

      gTailOpt.polyline  = editLine;
      gTailBase.polyline = editLine;
      shortPair.opt.updateGuidance(shortKnown, {2100.f, 0.f, 0.f}, goal, gTailOpt);
      shortPair.base.updateGuidance(shortKnown, {2100.f, 0.f, 0.f}, goal, gTailBase);
      expectGuidanceEqual(gTailOpt, gTailBase, "beyondKnown editLine init parity");
      requireNearD(gTailOpt.segmentCache.totalLengthD, 8000.0, 1e-6,
                   "editLine initial totalLengthD must be 8000");

      // Edit polyline[3] strictly after toCm (~2750) to lengthen totalLengthD (8000 -> 9000)
      gTailOpt.polyline[3]  = {6000.f, 0.f, 1500.f};
      gTailBase.polyline[3] = {6000.f, 0.f, 1500.f};
      shortPair.opt.updateGuidance(shortKnown, {2300.f, 0.f, 0.f}, goal, gTailOpt);
      shortPair.base.updateGuidance(shortKnown, {2300.f, 0.f, 0.f}, goal, gTailBase);
      expectGuidanceEqual(gTailOpt, gTailBase, "in-place edit strictly after toCm lengthen while beyondKnown parity");
      requireNearD(gTailOpt.segmentCache.totalLengthD, 9000.0, 1e-6,
                   "totalLengthD must update to 9000 after edit strictly after toCm");

      // Edit polyline[3] strictly after toCm (~2950) back to straight line (9000 -> 8000)
      gTailOpt.polyline[3]  = {6000.f, 0.f, 0.f};
      gTailBase.polyline[3] = {6000.f, 0.f, 0.f};
      shortPair.opt.updateGuidance(shortKnown, {2500.f, 0.f, 0.f}, goal, gTailOpt);
      shortPair.base.updateGuidance(shortKnown, {2500.f, 0.f, 0.f}, goal, gTailBase);
      expectGuidanceEqual(gTailOpt, gTailBase, "in-place edit strictly after toCm shorten while beyondKnown parity");
      requireNearD(gTailOpt.segmentCache.totalLengthD, 8000.0, 1e-6,
                   "totalLengthD must update back to 8000 after edit strictly after toCm");
    }

    // e) Guidance{} episode reset
    gOpt  = KnownRoads::Guidance{};
    gBase = BaselineKnownRoads::Guidance{};
    pair.opt.updateGuidance(knowledge, {50.f, 0.f, 0.f}, goal, gOpt);
    pair.base.updateGuidance(knowledge, {50.f, 0.f, 0.f}, goal, gBase);
    expectGuidanceEqual(gOpt, gBase, "Guidance{} episode reset parity");
  }
  }

// ============================================================================
// 3. Randomized 256..1024-Node Parity & Repeated Search Consistency
// ============================================================================

GraphPair makeRandomGraph(size_t nodeCount, Rng64& rng) {
  std::vector<KnownRoads::Node> nodes;
  std::vector<KnownRoads::Edge> edges;
  nodes.reserve(nodeCount);
  const size_t islandStart = (nodeCount * 7) / 8;
  for(size_t i = 0; i < nodeCount; ++i) {
    Vec3 p;
    if(i > 0 && i % 47 == 0) {
      // Occasional coincident coordinate (zero-length edge potential)
      p = nodes[i - 1].position;
      } else if(i >= islandStart) {
      // Disconnected island cluster far away
      p = Vec3{50000.f + rng.nextRange(-3000.f, 3000.f),
               rng.nextRange(0.f, 200.f),
               50000.f + rng.nextRange(-3000.f, 3000.f)};
      } else {
      p = Vec3{rng.nextRange(-15000.f, 15000.f),
               (i % 9 == 0) ? 800.f : 0.f,
               rng.nextRange(-15000.f, 15000.f)};
      }
    nodes.push_back({"rn_" + std::to_string(i), p});
    }

  const auto addEdge = [&](size_t a, size_t b, bool major) {
    const float len = (nodes[a].position - nodes[b].position).length();
    edges.push_back({a, b, len, major});
    };

  // Connected main spine + shortcuts
  for(size_t i = 1; i < islandStart; ++i) {
    addEdge(i - 1, i, (i % 3) != 0);
    if(i > 4 && (rng.nextU64() % 3 == 0)) {
      const size_t j = i - 1 - rng.nextIndex(std::min<size_t>(i - 1, 24));
      addEdge(j, i, (rng.nextU64() % 4) == 0);
      }
    }
  // Extra sparse chords within main component
  for(size_t k = 0; k < nodeCount / 2; ++k) {
    const size_t a = rng.nextIndex(islandStart);
    const size_t b = rng.nextIndex(islandStart);
    addEdge(a, b, (rng.nextU64() % 5) == 0);
    }
  // Disconnected island internal edges
  for(size_t i = islandStart + 1; i < nodeCount; ++i)
    addEdge(i - 1, i, (i % 2) == 0);

  return GraphPair(std::move(nodes), std::move(edges));
  }

void testParityRandomizedAndSearchWrap() {
  const std::array<size_t, 3>   sizes = {256, 512, 1024};
  const std::array<uint64_t, 3> seeds = {0x123456789ABCDEF0ULL, 0xCAFEBABE13370001ULL, 0xDEADBEEF87654321ULL};

  for(size_t si = 0; si < sizes.size(); ++si) {
    const size_t n = sizes[si];
    Rng64        rng(seeds[si]);
    const auto   pair        = makeRandomGraph(n, rng);
    const size_t islandStart = (n * 7) / 8;

    // 1. Multi-leg routine build() parity
    std::vector<size_t> routine;
    for(size_t r = 0; r < 10; ++r)
      routine.push_back(rng.nextIndex(islandStart));
    routine.push_back(n + 5); // out-of-range node ID ignored cleanly
    const Vec3 spawn = pair.opt.nodes()[rng.nextIndex(islandStart)].position;

    auto kOpt  = pair.opt.build(routine, spawn, false);
    auto kBase = pair.base.build(routine, spawn, false);
    expectKnowledgeEqual(kOpt, kBase, "random graph build(local) parity");

    const auto sOpt  = pair.opt.build({}, spawn, false);
    const auto sBase = pair.base.build({}, spawn, false);
    expectKnowledgeEqual(sOpt, sBase, "random graph build(stranger) parity");

    // 2. add() on connected nodes and disconnected island
    for(int a = 0; a < 4; ++a) {
      const std::vector<size_t> dest = {rng.nextIndex(islandStart), rng.nextIndex(islandStart)};
      const bool                okO  = pair.opt.add(kOpt, dest);
      const bool                okB  = pair.base.add(kBase, dest);
      require(okO == okB, "random graph add(connected) bool parity");
      expectKnowledgeEqual(kOpt, kBase, "random graph add(connected) knowledge parity");
      }
    {
      const std::vector<size_t> islandDest = {islandStart + rng.nextIndex(n - islandStart)};
      const bool                okO        = pair.opt.add(kOpt, islandDest);
      const bool                okB        = pair.base.add(kBase, islandDest);
      require(okO == okB && !okO, "random graph add(disconnected island) bool parity");
      expectKnowledgeEqual(kOpt, kBase, "random graph add(disconnected island) knowledge parity");
    }

    // 3. path() queries with & without PassageCheck
    WallSegment rWall{rng.nextRange(-5000.f, 5000.f), rng.nextRange(-5000.f, 5000.f),
                      rng.nextRange(-5000.f, 5000.f), rng.nextRange(-5000.f, 5000.f),
                      KnownRoads::Passage::Unknown};
    const KnownRoads::PassageCheck wallCheck = std::cref(rWall);
    for(int q = 0; q < 24; ++q) {
      const Vec3   sPos = pair.opt.nodes()[rng.nextIndex(n)].position + Vec3{rng.nextRange(-400.f, 400.f), 0.f, rng.nextRange(-400.f, 400.f)};
      const Vec3   gPos = pair.opt.nodes()[rng.nextIndex(n)].position + Vec3{rng.nextRange(-200.f, 200.f), 0.f, rng.nextRange(-200.f, 200.f)};
      const size_t dep  = (q % 3 == 0) ? rng.nextIndex(n) : KnownRoads::invalid;
      const auto   pO   = pair.opt.path(kOpt, sPos, gPos, (q % 2 == 0) ? wallCheck : KnownRoads::PassageCheck{}, dep);
      const auto   pB   = pair.base.path(kBase, sPos, gPos, (q % 2 == 0) ? wallCheck : KnownRoads::PassageCheck{}, dep);
      expectPathEqual(pO, pB, "random graph path() parity");
      }

    // 4. 120-step randomized walk with goal changes, deviations, resets, and dynamic walls
    KnownRoads::Guidance         gOpt;
    BaselineKnownRoads::Guidance gBase;
    Vec3                         pos  = spawn;
    Vec3                         goal = pair.opt.nodes()[rng.nextIndex(islandStart)].position;
    for(int step = 0; step < 120; ++step) {
      if(step % 35 == 0 && step > 0)
        goal = pair.opt.nodes()[rng.nextIndex(islandStart)].position;
      if(step % 50 == 0 && step > 0) {
        gOpt  = KnownRoads::Guidance{};
        gBase = BaselineKnownRoads::Guidance{};
        }
      if(step % 17 == 0) {
        // Large deviation jump
        pos = pair.opt.nodes()[rng.nextIndex(islandStart)].position +
              Vec3{rng.nextRange(-1200.f, 1200.f), 0.f, rng.nextRange(-1200.f, 1200.f)};
        } else {
        // Small movement step toward carrot or random perturbation
        const Vec3 delta = gOpt.initialized ? (gOpt.carrot - pos) : (goal - pos);
        const float len  = delta.length();
        if(len > 1.f)
          pos += delta * (std::min(len, 180.f) / len);
        pos += Vec3{rng.nextRange(-40.f, 40.f), 0.f, rng.nextRange(-40.f, 40.f)};
        }

      rWall.elsewhere = (step % 3 == 0) ? KnownRoads::Passage::Free : KnownRoads::Passage::Unknown;
      const KnownRoads::PassageCheck stepCheck = (step % 4 == 0) ? KnownRoads::PassageCheck{} : wallCheck;
      pair.opt.updateGuidance(kOpt, pos, goal, gOpt, stepCheck);
      pair.base.updateGuidance(kBase, pos, goal, gBase, stepCheck);
      expectGuidanceEqual(gOpt, gBase, "random 120-step walk updateGuidance parity");
      }
    }

  // 5. Repeated search consistency (>1000 consecutive path() / build() calls)
  {
    Rng64      rng(0x9988776655443322ULL);
    const auto pair  = makeGridGraph(16, 16, 1000.f);
    const auto known = makeAllKnown(pair.opt.nodes().size(), pair.opt.edges().size());
    for(int iter = 0; iter < 1200; ++iter) {
      const Vec3 s = pair.opt.nodes()[rng.nextIndex(256)].position + Vec3{50.f, 0.f, -30.f};
      const Vec3 g = pair.opt.nodes()[rng.nextIndex(256)].position;
      const auto pO = pair.opt.path(known, s, g);
      const auto pB = pair.base.path(known, s, g);
      expectPathEqual(pO, pB, "1200 consecutive path() consistency parity");
      if(iter % 10 == 0) {
        const std::vector<size_t> rt = {rng.nextIndex(256), rng.nextIndex(256), rng.nextIndex(256)};
        const auto                bO = pair.opt.build(rt, s);
        const auto                bB = pair.base.build(rt, s);
        expectKnowledgeEqual(bO, bB, "consecutive build() consistency parity");
        }
      }
  }
  }

// ============================================================================
// 4. Paired A/B/B/A Microbenchmarks
// ============================================================================

struct BenchStats final {
  double p50Ns = 0.0;
  double p95Ns = 0.0;
  };

BenchStats computeStats(std::vector<double> samples) {
  std::sort(samples.begin(), samples.end());
  const size_t n = samples.size();
  BenchStats   s{};
  if(n == 0)
    return s;
  s.p50Ns          = (n % 2 == 1) ? samples[n / 2] : 0.5 * (samples[n / 2 - 1] + samples[n / 2]);
  const size_t i95 = std::min(n - 1, size_t(double(n - 1) * 0.95));
  s.p95Ns          = samples[i95];
  return s;
  }

template <class Fn>
double measureBatchNs(size_t batch, Fn&& fn) {
  using Clock   = std::chrono::steady_clock;
  const auto t0 = Clock::now();
  for(size_t i = 0; i < batch; ++i)
    fn(i);
  std::atomic_signal_fence(std::memory_order_seq_cst);
  const auto t1 = Clock::now();
  return std::chrono::duration<double, std::nano>(t1 - t0).count() / double(batch);
  }

template <class FnA, class FnB>
void runABBA(const char* name, size_t rounds, size_t batch,
             FnA&& fnBefore, FnB&& fnAfter,
             uint64_t bAlloc, uint64_t bBytes,
             uint64_t aAlloc, uint64_t aBytes) {
  doNotOptimize(measureBatchNs(1, fnBefore));
  doNotOptimize(measureBatchNs(1, fnAfter));

  std::vector<double> beforeSamples;
  std::vector<double> afterSamples;
  beforeSamples.reserve(rounds * 2);
  afterSamples.reserve(rounds * 2);

  for(size_t r = 0; r < rounds; ++r) {
    if((r % 2) == 0) {
      beforeSamples.push_back(measureBatchNs(batch, fnBefore));
      afterSamples.push_back(measureBatchNs(batch, fnAfter));
      afterSamples.push_back(measureBatchNs(batch, fnAfter));
      beforeSamples.push_back(measureBatchNs(batch, fnBefore));
      } else {
      afterSamples.push_back(measureBatchNs(batch, fnAfter));
      beforeSamples.push_back(measureBatchNs(batch, fnBefore));
      beforeSamples.push_back(measureBatchNs(batch, fnBefore));
      afterSamples.push_back(measureBatchNs(batch, fnAfter));
      }
    }

  const BenchStats sb = computeStats(std::move(beforeSamples));
  const BenchStats sa = computeStats(std::move(afterSamples));
  std::printf("  %-34s before p50=%9.1f ns (p95=%9.1f ns, %4llu allocs / %7llu B) | "
              "after p50=%9.1f ns (p95=%9.1f ns, %4llu allocs / %7llu B)\n",
              name, sb.p50Ns, sb.p95Ns,
              static_cast<unsigned long long>(bAlloc), static_cast<unsigned long long>(bBytes),
              sa.p50Ns, sa.p95Ns,
              static_cast<unsigned long long>(aAlloc), static_cast<unsigned long long>(aBytes));
  }

void testPairedMicrobenchmarks() {
  constexpr size_t Rounds = 16;
  std::printf("[bench KnownRoads] (paired A/B/B/A, %zu quartets = %zu samples per variant):\n",
              Rounds, Rounds * 2);

  // 1. build() (512 nodes, 16-node routine) & path() (512 nodes, with/without PassageCheck)
  {
    const auto                grid      = makeGridGraph(16, 32, 1200.f);
    const auto                allKnown  = makeAllKnown(grid.opt.nodes().size(), grid.opt.edges().size());
    const std::vector<size_t> routine16 = {
      0, 35, 70, 105, 140, 175, 210, 245, 280, 315, 350, 385, 420, 455, 490, 511
      };
    const Vec3 spawn = grid.opt.nodes()[0].position;
    const Vec3 start = grid.opt.nodes()[0].position + Vec3{40.f, 0.f, 30.f};
    const Vec3 goal  = grid.opt.nodes()[511].position;
    WallSegment wall{-500.f, 600.f, 3000.f, 600.f, KnownRoads::Passage::Unknown};
    const KnownRoads::PassageCheck check = std::cref(wall);

    uint64_t bBuildA = 0, bBuildB = 0, aBuildA = 0, aBuildB = 0;
    {
      ScopedAllocCounter c(bBuildA, bBuildB);
      auto               k = grid.base.build(routine16, spawn);
      doNotOptimize(k);
    }
    {
      ScopedAllocCounter c(aBuildA, aBuildB);
      auto               k = grid.opt.build(routine16, spawn);
      doNotOptimize(k);
    }
    runABBA("build(512_nodes,16_routine)", Rounds, 4,
            [&](size_t) {
              auto k = grid.base.build(routine16, spawn);
              doNotOptimize(k);
              },
            [&](size_t) {
              auto k = grid.opt.build(routine16, spawn);
              doNotOptimize(k);
              },
            bBuildA, bBuildB, aBuildA, aBuildB);

    uint64_t bPathPlainA = 0, bPathPlainB = 0, aPathPlainA = 0, aPathPlainB = 0;
    {
      ScopedAllocCounter c(bPathPlainA, bPathPlainB);
      auto               p = grid.base.path(allKnown, start, goal);
      doNotOptimize(p);
    }
    {
      ScopedAllocCounter c(aPathPlainA, aPathPlainB);
      auto               p = grid.opt.path(allKnown, start, goal);
      doNotOptimize(p);
    }
    runABBA("path(512_nodes,no_passage)", Rounds, 16,
            [&](size_t) {
              auto p = grid.base.path(allKnown, start, goal);
              doNotOptimize(p);
              },
            [&](size_t) {
              auto p = grid.opt.path(allKnown, start, goal);
              doNotOptimize(p);
              },
            bPathPlainA, bPathPlainB, aPathPlainA, aPathPlainB);

    uint64_t bPathWallA = 0, bPathWallB = 0, aPathWallA = 0, aPathWallB = 0;
    {
      ScopedAllocCounter c(bPathWallA, bPathWallB);
      auto               p = grid.base.path(allKnown, start, goal, check);
      doNotOptimize(p);
    }
    {
      ScopedAllocCounter c(aPathWallA, aPathWallB);
      auto               p = grid.opt.path(allKnown, start, goal, check);
      doNotOptimize(p);
    }
    runABBA("path(512_nodes,with_passage)", Rounds, 16,
            [&](size_t) {
              auto p = grid.base.path(allKnown, start, goal, check);
              doNotOptimize(p);
              },
            [&](size_t) {
              auto p = grid.opt.path(allKnown, start, goal, check);
              doNotOptimize(p);
              },
            bPathWallA, bPathWallB, aPathWallA, aPathWallB);
  }

  // 2. Steady-state updateGuidance() on 64-node, 256-node, and 512-node routes (without & with PassageCheck)
  const std::array<size_t, 3> routeSizes = {64, 256, 512};
  for(const size_t routeNodes : routeSizes) {
    const auto pair     = makeSnakeRouteGraph(routeNodes, 500.f);
    const auto allKnown = makeAllKnown(pair.opt.nodes().size(), pair.opt.edges().size());
    const Vec3 goal     = pair.opt.nodes().back().position + Vec3{1500.f, 0.f, 0.f};

    KnownRoads::Guidance         gOpt;
    BaselineKnownRoads::Guidance gBase;
    const size_t                 midIdx = routeNodes / 2;
    for(size_t i = 0; i <= midIdx; ++i) {
      const Vec3 p = pair.opt.nodes()[i].position;
      pair.opt.updateGuidance(allKnown, p, goal, gOpt);
      pair.base.updateGuidance(allKnown, p, goal, gBase);
      }
    require(gOpt.polyline.size() == routeNodes && !gOpt.beyondKnown,
            "steady-state bench route size must match requested routeNodes");

    const Vec3 posA = pair.opt.nodes()[midIdx].position + Vec3{20.f, 0.f, 25.f};
    const Vec3 posB = pair.opt.nodes()[midIdx].position + Vec3{-20.f, 0.f, -25.f};
    WallSegment wall{-1e6f, -1e6f, -1e6f, -1e6f, KnownRoads::Passage::Unknown};
    const KnownRoads::PassageCheck check = std::cref(wall);

    // Without PassageCheck
    uint64_t bNoPassA = 0, bNoPassB = 0, aNoPassA = 0, aNoPassB = 0;
    {
      ScopedAllocCounter c(bNoPassA, bNoPassB);
      pair.base.updateGuidance(allKnown, posA, goal, gBase);
      doNotOptimize(gBase);
    }
    {
      ScopedAllocCounter c(aNoPassA, aNoPassB);
      pair.opt.updateGuidance(allKnown, posA, goal, gOpt);
      doNotOptimize(gOpt);
    }
    char labelNoPass[64];
    std::snprintf(labelNoPass, sizeof(labelNoPass), "updateGuidance(%zu,no_passage)", routeNodes);
    runABBA(labelNoPass, Rounds, 64,
            [&](size_t i) {
              pair.base.updateGuidance(allKnown, (i & 1u) ? posA : posB, goal, gBase);
              doNotOptimize(gBase);
              },
            [&](size_t i) {
              pair.opt.updateGuidance(allKnown, (i & 1u) ? posA : posB, goal, gOpt);
              doNotOptimize(gOpt);
              },
            bNoPassA, bNoPassB, aNoPassA, aNoPassB);

    // With PassageCheck
    uint64_t bPassA = 0, bPassB = 0, aPassA = 0, aPassB = 0;
    {
      ScopedAllocCounter c(bPassA, bPassB);
      pair.base.updateGuidance(allKnown, posA, goal, gBase, check);
      doNotOptimize(gBase);
    }
    {
      ScopedAllocCounter c(aPassA, aPassB);
      pair.opt.updateGuidance(allKnown, posA, goal, gOpt, check);
      doNotOptimize(gOpt);
    }
    char labelPass[64];
    std::snprintf(labelPass, sizeof(labelPass), "updateGuidance(%zu,with_passage)", routeNodes);
    runABBA(labelPass, Rounds, 64,
            [&](size_t i) {
              pair.base.updateGuidance(allKnown, (i & 1u) ? posA : posB, goal, gBase, check);
              doNotOptimize(gBase);
              },
            [&](size_t i) {
              pair.opt.updateGuidance(allKnown, (i & 1u) ? posA : posB, goal, gOpt, check);
              doNotOptimize(gOpt);
              },
            bPassA, bPassB, aPassA, aPassB);
    }

  std::printf("Scope note: timings and allocation counts apply strictly to isolated synthetic-graph "
              "microbenchmarks of KnownRoads; do not extrapolate isolated synthetic microbenchmarks "
              "to full-game FPS or total engine RSS.\n");
  }

} // namespace

int main() {
  testAllocAccounting();
  testParityDeterministicCases();
  testParityRandomizedAndSearchWrap();
  testPairedMicrobenchmarks();
  std::printf("KnownRoads perf and parity contract: all checks passed\n");
  return EXIT_SUCCESS;
  }
