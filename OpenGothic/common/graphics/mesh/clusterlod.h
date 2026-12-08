#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace ClusterLod {

constexpr uint32_t MaxVertices = 64;
constexpr uint32_t MaxTriangles = 64;
constexpr uint32_t MaxFoliageVertices = 256;
constexpr uint32_t MaxFoliageTriangles = 128;
constexpr uint32_t NoGroup = std::numeric_limits<uint32_t>::max();

using Point = std::array<float, 3>;
using Edge  = std::array<uint32_t, 2>;

inline std::array<uint32_t, 3> canonicalFace(uint32_t a, uint32_t b, uint32_t c) {
  if(a > b) std::swap(a, b);
  if(b > c) std::swap(b, c);
  if(a > b) std::swap(a, b);
  return {a, b, c};
  }

// Per-edge incidence over canonical position IDs, shared by builder, cooker and census.
// Keeps normal 2-face manifold edges and balanced 4-face interior edges of two-sided sheets
// simplifiable, while treating open borders, two-sided sheet borders and 3+ face junctions as boundaries.
struct EdgeIncidence {
  int                     winding       = 0;
  uint32_t                count         = 0;
  std::array<uint32_t, 3> face0         = {};
  std::array<uint32_t, 3> face1         = {};
  int                     face0Winding  = 0;
  int                     face1Winding  = 0;
  uint8_t                 distinctFaces = 0; // 0, 1, 2, or 3 (3+ distinct faces)

  void add(uint32_t from, uint32_t to, const std::array<uint32_t, 3>& face) {
    const int sign = from < to ? 1 : -1;
    winding += sign;
    ++count;
    if(distinctFaces == 0) {
      face0 = face;
      face0Winding = sign;
      distinctFaces = 1;
      }
    else if(face == face0) {
      face0Winding += sign;
      }
    else if(distinctFaces == 1) {
      face1 = face;
      face1Winding = sign;
      distinctFaces = 2;
      }
    else if(distinctFaces == 2 && face == face1) {
      face1Winding += sign;
      }
    else {
      distinctFaces = 3;
      }
    }

  bool isInterior() const {
    if(winding != 0 || distinctFaces != 2)
      return false;
    return count == 2 || (count == 4 && face0Winding == 0 && face1Winding == 0);
    }
  };

struct Vertex {
  Point                position; // world centimetres
  Point                normal;
  std::array<float, 2> uv;
  uint32_t             color;    // RGBA8, red in the low byte
  };

struct Skin {
  uint16_t first, second;
  uint8_t weight; // weight of first; second uses the complement
  std::array<uint8_t, 3> reserved{};

  bool operator==(const Skin&) const = default;
  };

struct Triangle {
  std::array<uint32_t, 3> vertices;
  uint32_t               material;
  bool                   locked = false; // stays in the cut at level 0
  };

struct Sphere {
  Point center;
  float radius;
  };

// Both sides of a replacement use this exact sphere and error when selecting a cut.
struct Group {
  Sphere bounds;
  float  errorCm; // positive infinity for a terminal group
  };

struct Cluster {
  Sphere   bounds;      // tight bounds of this meshlet, for culling
  uint32_t level;
  uint32_t material;
  uint32_t refinedGroup; // transition that produced this meshlet, or NoGroup at level 0 (error 0)
  uint32_t parentGroup;  // transition that replaces this meshlet, including terminal groups
  uint32_t vertexOffset;
  uint32_t indexOffset;
  uint32_t vertexCount;
  uint32_t triangleCount;
  };

struct Graph {
  std::vector<Vertex>   vertices;      // input vertex IDs and bit patterns are retained
  std::vector<uint32_t> vertexIndices; // meshlet-local vertex to graph vertex
  std::vector<uint8_t>  indices;       // three meshlet-local indices per triangle
  std::vector<Cluster>  clusters;
  std::vector<Group>    groups;
  std::vector<Skin>     skin;         // optional, parallel to vertices

  size_t byteSize() const; // payload bytes, excluding vector bookkeeping and capacity
  };

// Open borders, two-sided sheet borders and non-manifold edges are derived from the triangles.
// A nonzero boundary flag also freezes its position; pinnedEdges keeps the named position pairs
// present as edges on every cut (used for cross-chunk non-manifold contacts).
Graph build(std::span<const Vertex> vertices, std::span<const Triangle> triangles,
            std::span<const uint8_t> boundary, std::span<const Edge> pinnedEdges = {});

enum class StopReason { Reduction, Material, Boundary, Locked, Area, Count };
enum class CensusVariant { Normal, NoMaterials, NoOpenBorder, NoBoundaries, NoAttributeSeams, AnyReduction, PositionsOnly };

struct BuildStats {
  std::vector<float> positionErrorCm; // parallel to Graph::groups
  std::array<size_t, size_t(StopReason::Count)> stoppedGroups{}, stoppedTriangles{};
  std::vector<float> dilationCm; // foliage transitions, parallel to Graph::groups
  };

// Counterfactual variants are for the census and can discard material or boundary guarantees.
Graph buildWithStats(std::span<const Vertex> vertices, std::span<const Triangle> triangles,
                     std::span<const uint8_t> boundary, BuildStats& stats,
                     CensusVariant variant = CensusVariant::Normal,
                     std::span<const Edge> pinnedEdges = {});

// Tree profile. Mark bark triangles locked and keep their original geometry.
Graph buildFoliage(std::span<const Vertex> vertices, std::span<const Triangle> triangles,
                   std::span<const uint8_t> boundary, BuildStats& stats, bool logical128 = true,
                   std::span<const Skin> skin = {});

struct View {
  Point camera;
  float viewportHeight;     // positive, in pixels
  float verticalProjection; // positive magnitude of projection[1][1] for a perspective camera
  Point forward = {};       // unit direction into the main view
  float farDepth = 0;       // positive to protect transitions that cross the far clip plane
  float farGuard = 0;       // half width of the precision band around the plane, in centimetres
  };

float projectError(const Group& group, const View& view);
std::vector<uint32_t> selectCut(const Graph& graph, const View& view, float thresholdPx);

struct ProxyBudget {
  float  targetRatio  = 0.05f; // target proxy triangles <= 5% of L0
  float  minErrorCm   = 8.0f;  // always collapse details with error <= 8 cm
  float  maxErrorCm   = std::numeric_limits<float>::infinity(); // allow up to coarsest valid DAG cut
  size_t minTriangles = 128;   // do not push error above minErrorCm once below this count
  };

struct ProxyCut {
  std::vector<uint32_t> clusters;       // sorted cluster indices forming a watertight cut
  float                 selectedErrorCm = 0.f;
  size_t                l0Triangles     = 0;
  size_t                proxyTriangles  = 0;
  };

// Selects a deterministic, watertight world-space error cut for ray-tracing proxy BLAS,
// respecting optional blocked group flags (parallel to groups).
ProxyCut selectProxyCut(std::span<const Cluster> clusters, std::span<const Group> groups,
                        const ProxyBudget& budget = {}, std::span<const uint8_t> blockedGroups = {});

inline ProxyCut selectProxyCut(const Graph& graph, const ProxyBudget& budget = {},
                               std::span<const uint8_t> blockedGroups = {}) {
  return selectProxyCut(graph.clusters, graph.groups, budget, blockedGroups);
  }

}
