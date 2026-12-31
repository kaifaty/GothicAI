// Hierarchy construction adapted from meshoptimizer v1.3 demo/clusterlod.h.
// Copyright (C) 2016-2026, by Arseny Kapoulkine (arseny.kapoulkine@gmail.com).
// Distributed under the MIT license in Jivat/lib/meshoptimizer/LICENSE.md.
#include "clusterlod.h"

#include <meshoptimizer.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <numeric>
#include <set>
#include <stdexcept>
#include <unordered_map>

namespace ClusterLod {
namespace {

constexpr size_t GroupSize = 16;
constexpr float Infinity = std::numeric_limits<float>::infinity();
constexpr std::array<float, 9> AttributeWeightsCm = {50.f, 50.f, 50.f, 25.f, 25.f, 20.f, 20.f, 20.f, 20.f};

enum class Profile { World, Foliage64, Foliage128 };

using Indices = std::vector<uint32_t>;
using Boundary = std::map<Edge, int>;
struct BoundaryEdge {
  int      winding       = 0;
  uint32_t count         = 0;
  uint8_t  distinctFaces = 0;
  bool operator==(const BoundaryEdge&) const = default;
  };
using SheetBoundary = std::map<Edge, BoundaryEdge>;
using MaterialContours = std::map<uint32_t, Boundary>;
using BorderMoves = std::map<uint32_t, Point>;

struct Wedge {
  Point                position;
  std::array<float, 9> attributes;
  uint32_t             vertex;
  uint32_t             material;
  };

uint32_t offset(size_t size) {
  if(size >= NoGroup)
    throw std::length_error("Cluster LOD graph exceeds 32-bit indices");
  return uint32_t(size);
  }

double distance(const Point& a, const Point& b) {
  const double x = double(a[0]) - b[0];
  const double y = double(a[1]) - b[1];
  const double z = double(a[2]) - b[2];
  return std::sqrt(x*x + y*y + z*z);
  }

using Vector = std::array<double, 3>;

Vector delta(const Point& a, const Point& b) {
  return {double(a[0]) - b[0], double(a[1]) - b[1], double(a[2]) - b[2]};
  }

double dot(const Vector& a, const Vector& b) {
  return std::inner_product(a.begin(), a.end(), b.begin(), 0.);
  }

Vector normal(const Point& a, const Point& b, const Point& c) {
  const auto u = delta(b, a), v = delta(c, a);
  return {u[1]*v[2] - u[2]*v[1], u[2]*v[0] - u[0]*v[2], u[0]*v[1] - u[1]*v[0]};
  }

float enclosingRadius(double radius) {
  const float rounded = float(radius);
  return double(rounded) < radius ? std::nextafter(rounded, Infinity) : rounded;
  }

void addEdge(Boundary& edges, uint32_t from, uint32_t to) {
  if(from != to)
    edges[{std::min(from, to), std::max(from, to)}] += (from < to ? 1 : -1);
  }

void discardInteriorEdges(Boundary& edges) {
  std::erase_if(edges, [](const auto& edge) { return edge.second == 0; });
  }

double distanceToSegment(const Point& point, const Point& from, const Point& to) {
  std::array<double, 3> a, b;
  double dot = 0, lengthSquared = 0;
  for(size_t k = 0; k < a.size(); ++k) {
    a[k] = double(point[k]) - from[k];
    b[k] = double(to[k]) - from[k];
    dot += a[k] * b[k];
    lengthSquared += b[k] * b[k];
    }
  const double t = lengthSquared > 0 ? std::clamp(dot / lengthSquared, 0.0, 1.0) : 0;
  double squared = 0;
  for(size_t k = 0; k < a.size(); ++k) {
    const double delta = a[k] - b[k] * t;
    squared += delta * delta;
    }
  return std::sqrt(squared);
  }

Sphere mergeSpheres(std::span<const Sphere> spheres) {
  const auto bounds = meshopt_computeSphereBounds(spheres.front().center.data(), spheres.size(), sizeof(Sphere),
                                                  &spheres.front().radius, sizeof(Sphere));
  const Point center = {bounds.center[0], bounds.center[1], bounds.center[2]};
  double radius = bounds.radius;
  for(const auto& child : spheres)
    radius = std::max(radius, distance(center, child.center) + child.radius);
  // Leave room for roundoff in the shader's float length and subtraction.
  return {center, enclosingRadius(radius + 8 * std::numeric_limits<float>::epsilon() * std::max(1.0, radius))};
  }

struct WedgeKeyHash {
  size_t operator()(const std::array<uint32_t, 10>& key) const noexcept {
    uint64_t h = 0x9e3779b97f4a7c15ull;
    for(uint32_t word : key) {
      h ^= word;
      h *= 0xbf58476d1ce4e5b9ull;
      h ^= h >> 30;
      }
    return static_cast<size_t>(h);
    }
  };

class Builder {
  public:
    Builder(std::span<const Vertex> vertices, std::span<const Triangle> triangles,
            std::span<const uint8_t> boundary, BuildStats* stats, CensusVariant variant,
            Profile profile = Profile::World, std::span<const Skin> skin = {},
            std::span<const Edge> pinnedEdges = {});
    Graph finish();

  private:
    Graph result;
    std::vector<Wedge> wedges;
    Indices positions; // wedge to the canonical representative at its position
    Indices meshletWedges; // parallel to result.vertexIndices, for the build only
    Indices live;
    std::vector<uint8_t> fixed; // position locks from the chunk and finished branches
    std::set<Edge> pinnedPositionEdges; // canonical position-edge pairs that must survive on every cut
    Indices materials;
    std::vector<float> coverageErrors;
    BuildStats* stats;
    CensusVariant variant;
    Profile profile;
    std::vector<uint8_t> scratchGroupLocks;
    std::vector<uint8_t> scratchPosLocks;
    Indices scratchTouchedGroupLocks;
    Indices scratchTouchedPosLocks;
    mutable Indices scratchLockStamp;
    mutable uint32_t scratchLockGen = 0;
    Indices scratchChartStamp;
    Indices scratchChartWedge;
    uint32_t scratchChartGen = 0;
    struct ChartSlot {
      uint32_t stamp = 0;
      uint32_t pos = 0;
      uint32_t mat = 0;
      uint32_t wedge = 0;
      };
    std::vector<ChartSlot> scratchMixedCharts;
    uint32_t scratchMixedChartGen = 0;

    void clusterize(const Indices& indices, uint32_t level, uint32_t refinedGroup, Indices& output);
    void appendIndices(Indices& target, const Cluster& cluster, bool remapPositions) const;
    std::vector<Indices> partition() const;
    std::vector<uint8_t> lockBoundary(const std::vector<Indices>& partitions) const;
    Group groupBounds(const Indices& clusters) const;
    void finishGroup(const Indices& clusters, const std::vector<uint8_t>& locks,
                     Indices& pending, std::vector<uint8_t>& nextFixed);
    Boundary openBoundary(const Indices& indices) const;
    SheetBoundary sheetBoundary(const Indices& indices) const;
    bool retainsLocks(const Indices& original, const Indices& simplified, const std::vector<uint8_t>& locks) const;
    bool retainsPinnedEdges(const Indices& original, const Indices& simplified) const;
    MaterialContours materialContours(const Indices& indices, const SheetBoundary& open) const;
    float materialError(const MaterialContours& original, const Indices& simplified, const SheetBoundary& open) const;
    float foldError(const Indices& original, const Indices& simplified) const;
    bool retainsFoliageBoundary(const Indices& original, const Indices& simplified,
                                const Boundary& open, const Boundary& replacement,
                                const std::vector<uint8_t>& locks) const;
    bool dilateBorders(const Indices& original, const Indices& simplified, const Boundary& open,
                       const Boundary& replacement, const std::vector<uint8_t>& locks,
                       float budget, BorderMoves& moves, float& dilation) const;
    void applyBorderMoves(Indices& simplified, const BorderMoves& moves, std::vector<uint8_t>& nextFixed);
  };

Builder::Builder(std::span<const Vertex> vertices, std::span<const Triangle> triangles,
                 std::span<const uint8_t> boundary, BuildStats* stats, CensusVariant variant, Profile profile,
                 std::span<const Skin> skin, std::span<const Edge> pinnedEdges)
  : stats(stats), variant(variant), profile(profile) {
  if(boundary.size() != vertices.size())
    throw std::invalid_argument("Cluster LOD requires one boundary flag per vertex");
  if(!skin.empty() && skin.size() != vertices.size())
    throw std::invalid_argument("Tree DAG requires one set of joint weights per vertex");
  for(const auto& edge : pinnedEdges) {
    if(edge[0] >= vertices.size() || edge[1] >= vertices.size())
      throw std::out_of_range("Cluster LOD pinned edge vertex index");
    }
  offset(vertices.size());
  result.vertices.assign(vertices.begin(), vertices.end());
  result.skin.assign(skin.begin(), skin.end());
  if(triangles.empty())
    return;

  Indices indices, locked;
  Indices vertexWedge(vertices.size(), NoGroup);
  uint32_t foliageMaterial = NoGroup;
  indices.reserve(triangles.size() * 3);
  std::unordered_map<std::array<uint32_t, 10>, uint32_t, WedgeKeyHash> unique;
  unique.reserve(std::min(triangles.size() * 3, vertices.size()));
  for(const auto& triangle : triangles) {
    const uint32_t material = variant == CensusVariant::NoMaterials && !triangle.locked ? 0 : triangle.material;
    if(profile != Profile::World && !triangle.locked) {
      if(foliageMaterial != NoGroup && material != foliageMaterial)
        throw std::invalid_argument("Tree DAG expects one foliage material");
      foliageMaterial = material;
      }
    for(const auto id : triangle.vertices) {
      if(id >= vertices.size())
        throw std::out_of_range("Cluster LOD vertex index");
      const auto& vertex = vertices[id];
      const auto& p = vertex.position;
      const auto& n = vertex.normal;
      const auto& uv = vertex.uv;
      for(float value : {p[0], p[1], p[2], n[0], n[1], n[2], uv[0], uv[1]}) {
        if(!std::isfinite(value))
          throw std::invalid_argument("Cluster LOD requires finite positions and attributes");
        }
      const std::array<uint32_t, 10> key = {
        std::bit_cast<uint32_t>(p[0]), std::bit_cast<uint32_t>(p[1]), std::bit_cast<uint32_t>(p[2]),
        std::bit_cast<uint32_t>(n[0]), std::bit_cast<uint32_t>(n[1]), std::bit_cast<uint32_t>(n[2]),
        std::bit_cast<uint32_t>(uv[0]), std::bit_cast<uint32_t>(uv[1]), vertex.color, material,
        };
      const auto [it, inserted] = unique.try_emplace(key, offset(wedges.size()));
      if(inserted) {
        Wedge wedge = {p, {n[0], n[1], n[2], uv[0], uv[1]}, id, material};
        for(size_t channel = 0; channel < 4; ++channel)
          wedge.attributes[5 + channel] = float((vertex.color >> (channel * 8)) & 255u) / 255.f;
        wedges.push_back(wedge);
        materials.push_back(material);
        fixed.push_back(0);
        }
      else if(!skin.empty() && skin[id] != skin[wedges[it->second].vertex]) {
        throw std::invalid_argument("Tree DAG coincident vertices have different joint weights");
        }
      if(vertexWedge[id] == NoGroup)
        vertexWedge[id] = it->second;
      if(boundary[id] || triangle.locked)
        fixed[it->second] = meshopt_SimplifyVertex_Lock;
      (triangle.locked ? locked : indices).push_back(it->second);
      }
    }

  positions.resize(wedges.size());
  meshopt_generatePositionRemap(positions.data(), wedges.front().position.data(), wedges.size(), sizeof(Wedge));
  for(size_t i = 0; i < wedges.size(); ++i) {
    if(!skin.empty() && skin[wedges[i].vertex] != skin[wedges[positions[i]].vertex])
      throw std::invalid_argument("Tree DAG coincident vertices have different joint weights");
    fixed[positions[i]] |= fixed[i];
    }
  if(profile == Profile::World) {
    for(const auto& edge : pinnedEdges) {
      const uint32_t w0 = vertexWedge[edge[0]], w1 = vertexWedge[edge[1]];
      if(w0 == NoGroup || w1 == NoGroup)
        continue;
      const uint32_t p0 = positions[w0], p1 = positions[w1];
      fixed[p0] = meshopt_SimplifyVertex_Lock;
      fixed[p1] = meshopt_SimplifyVertex_Lock;
      if(p0 != p1)
        pinnedPositionEdges.insert({std::min(p0, p1), std::max(p0, p1)});
      }
    for(size_t i = 0; i < locked.size(); i += 3) {
      for(size_t j = 0; j < 3; ++j) {
        const uint32_t p0 = positions[locked[i + j]];
        const uint32_t p1 = positions[locked[i + (j + 1) % 3]];
        if(p0 != p1)
          pinnedPositionEdges.insert({std::min(p0, p1), std::max(p0, p1)});
        }
      }
    }
  clusterize(indices, 0, NoGroup, live);
  if(!locked.empty()) {
    // Remove these faces from the partitioner. Pin their coincident positions
    // on adjoining pieces as well, so a mixed cut cannot open the contact.
    Indices terminal;
    clusterize(locked, 0, NoGroup, terminal);
    const auto id = offset(result.groups.size());
    auto group = groupBounds(terminal);
    group.errorCm = Infinity;
    for(const auto cluster : terminal)
      result.clusters[cluster].parentGroup = id;
    result.groups.push_back(group);
    coverageErrors.push_back(0);
    if(stats) {
      stats->positionErrorCm.push_back(Infinity);
      if(profile != Profile::World)
        stats->dilationCm.push_back(0);
      ++stats->stoppedGroups[size_t(StopReason::Locked)];
      stats->stoppedTriangles[size_t(StopReason::Locked)] += locked.size()/3;
      }
    }
  }

void Builder::clusterize(const Indices& indices, uint32_t level, uint32_t refinedGroup, Indices& output) {
  std::map<uint32_t, Indices> byMaterial;
  for(size_t i = 0; i < indices.size(); i += 3) {
    auto& materialIndices = byMaterial[wedges[indices[i]].material];
    materialIndices.insert(materialIndices.end(), indices.data() + i, indices.data() + i + 3);
    }

  for(const auto& [material, materialIndices] : byMaterial) {
    const size_t maxVertices = profile == Profile::Foliage128 ? MaxFoliageVertices : MaxVertices;
    const size_t maxTriangles = profile == Profile::Foliage128 ? MaxFoliageTriangles : MaxTriangles;
    const size_t minTriangles = maxTriangles / 3;
    const size_t capacity = meshopt_buildMeshletsBound(materialIndices.size(), maxVertices, minTriangles);
    std::vector<meshopt_Meshlet> meshlets(capacity);
    Indices vertexIndices(materialIndices.size());
    std::vector<uint8_t> localIndices(materialIndices.size());
    const auto count = meshopt_buildMeshletsFlex(meshlets.data(), vertexIndices.data(), localIndices.data(),
                                               materialIndices.data(), materialIndices.size(), wedges.front().position.data(),
                                               wedges.size(), sizeof(Wedge), maxVertices, minTriangles, maxTriangles, 0.f, 2.f);
    for(size_t i = 0; i < count; ++i) {
      const auto& m = meshlets[i];
      const auto ids = std::span(vertexIndices).subspan(m.vertex_offset, m.vertex_count);
      std::array<Point, MaxFoliageVertices> points;
      for(size_t j = 0; j < ids.size(); ++j)
        points[j] = wedges[ids[j]].position;
      const auto b = meshopt_computeSphereBounds(points.front().data(), ids.size(), sizeof(Point), nullptr, 0);
      const Point center = {b.center[0], b.center[1], b.center[2]};
      double radius = b.radius;
      for(size_t j = 0; j < ids.size(); ++j)
        radius = std::max(radius, distance(center, points[j]));

      output.push_back(offset(result.clusters.size()));
      result.clusters.push_back({{center, enclosingRadius(radius)}, level, material, refinedGroup, NoGroup,
                                offset(result.vertexIndices.size()), offset(result.indices.size()),
                                m.vertex_count, m.triangle_count});
      for(uint32_t id : ids)
        result.vertexIndices.push_back(wedges[id].vertex);
      meshletWedges.insert(meshletWedges.end(), ids.begin(), ids.end());
      const auto* first = localIndices.data() + m.triangle_offset;
      result.indices.insert(result.indices.end(), first, first + size_t(m.triangle_count) * 3);
      }
    }
  }

void Builder::appendIndices(Indices& target, const Cluster& cluster, bool remapPositions) const {
  const auto indices = std::span(result.indices).subspan(cluster.indexOffset, size_t(cluster.triangleCount) * 3);
  for(uint8_t index : indices) {
    const uint32_t wedge = meshletWedges[cluster.vertexOffset + index];
    target.push_back(remapPositions ? positions[wedge] : wedge);
    }
  }

std::vector<Indices> Builder::partition() const {
  if(live.size() <= GroupSize)
    return {live};

  Indices indices, counts, groups(live.size());
  for(uint32_t id : live) {
    const auto& cluster = result.clusters[id];
    appendIndices(indices, cluster, true);
    counts.push_back(cluster.triangleCount * 3);
    }
  const size_t count = meshopt_partitionClusters(groups.data(), indices.data(), indices.size(), counts.data(),
                                                counts.size(), wedges.front().position.data(), wedges.size(),
                                                sizeof(Wedge), GroupSize);
  std::vector<Indices> partitions(count);
  for(size_t i = 0; i < live.size(); ++i)
    partitions[groups[i]].push_back(live[i]);
  return partitions;
  }

std::vector<uint8_t> Builder::lockBoundary(const std::vector<Indices>& partitions) const {
  if(variant == CensusVariant::NoBoundaries)
    return std::vector<uint8_t>(wedges.size());
  Indices owner(wedges.size(), NoGroup);
  auto positionLocks = fixed;
  for(uint32_t group = 0; group < partitions.size(); ++group) {
    for(uint32_t id : partitions[group]) {
      const auto& cluster = result.clusters[id];
      for(uint32_t wedge : std::span(meshletWedges).subspan(cluster.vertexOffset, cluster.vertexCount)) {
        const uint32_t position = positions[wedge];
        if(owner[position] != NoGroup && owner[position] != group)
          positionLocks[position] = meshopt_SimplifyVertex_Lock;
        owner[position] = group;
        }
      }
    }
  std::vector<uint8_t> locks(wedges.size());
  for(size_t i = 0; i < locks.size(); ++i)
    locks[i] = positionLocks[positions[i]];
  return locks;
  }

Group Builder::groupBounds(const Indices& clusters) const {
  std::vector<Sphere> spheres;
  Group group = {};
  for(uint32_t id : clusters) {
    const auto& cluster = result.clusters[id];
    spheres.push_back(cluster.bounds);
    if(cluster.refinedGroup != NoGroup) {
      const auto& refined = result.groups[cluster.refinedGroup];
      spheres.push_back(refined.bounds);
      group.errorCm = std::max(group.errorCm, refined.errorCm);
      }
    }
  group.bounds = mergeSpheres(spheres);
  return group;
  }

Boundary Builder::openBoundary(const Indices& indices) const {
  Boundary edges;
  for(size_t i = 0; i < indices.size(); i += 3)
    for(size_t j = 0; j < 3; ++j)
      addEdge(edges, positions[indices[i+j]], positions[indices[i+(j+1)%3]]);
  discardInteriorEdges(edges);
  return edges;
  }

SheetBoundary Builder::sheetBoundary(const Indices& indices) const {
  std::map<Edge, EdgeIncidence> incidence;
  for(size_t i = 0; i < indices.size(); i += 3) {
    const uint32_t p0 = positions[indices[i]];
    const uint32_t p1 = positions[indices[i+1]];
    const uint32_t p2 = positions[indices[i+2]];
    if(p0 == p1 || p1 == p2 || p2 == p0)
      continue;
    const auto face = canonicalFace(p0, p1, p2);
    const std::array<uint32_t, 3> tri = {p0, p1, p2};
    for(size_t j = 0; j < 3; ++j) {
      const uint32_t a = tri[j], b = tri[(j + 1) % 3];
      incidence[{std::min(a, b), std::max(a, b)}].add(a, b, face);
      }
    }
  SheetBoundary out;
  for(const auto& [edge, state] : incidence) {
    if(!state.isInterior())
      out.emplace(edge, BoundaryEdge{state.winding, state.count, state.distinctFaces});
    }
  return out;
  }

bool Builder::retainsLocks(const Indices& original, const Indices& simplified, const std::vector<uint8_t>& locks) const {
  if(scratchLockStamp.size() < wedges.size())
    scratchLockStamp.resize(wedges.size(), 0);
  if(scratchLockGen == std::numeric_limits<uint32_t>::max()) {
    std::fill(scratchLockStamp.begin(), scratchLockStamp.end(), uint32_t(0));
    scratchLockGen = 1;
    }
  else {
    ++scratchLockGen;
    }

  size_t remaining = 0;
  for(uint32_t wedge : original) {
    if(locks[wedge] & meshopt_SimplifyVertex_Lock) {
      const uint32_t pos = positions[wedge];
      if(scratchLockStamp[pos] != scratchLockGen) {
        scratchLockStamp[pos] = scratchLockGen;
        ++remaining;
        }
      }
    }
  if(remaining == 0)
    return true;
  for(uint32_t wedge : simplified) {
    const uint32_t pos = positions[wedge];
    if(scratchLockStamp[pos] == scratchLockGen) {
      scratchLockStamp[pos] = 0;
      if(--remaining == 0)
        return true;
      }
    }
  return false;
  }

bool Builder::retainsPinnedEdges(const Indices& original, const Indices& simplified) const {
  if(pinnedPositionEdges.empty())
    return true;
  std::set<Edge> required;
  for(size_t i = 0; i < original.size(); i += 3) {
    for(size_t j = 0; j < 3; ++j) {
      const uint32_t a = positions[original[i + j]];
      const uint32_t b = positions[original[i + (j + 1) % 3]];
      if(a == b)
        continue;
      const Edge edge = {std::min(a, b), std::max(a, b)};
      if(pinnedPositionEdges.contains(edge))
        required.insert(edge);
      }
    }
  if(required.empty())
    return true;
  for(size_t i = 0; i < simplified.size(); i += 3) {
    for(size_t j = 0; j < 3; ++j) {
      const uint32_t a = positions[simplified[i + j]];
      const uint32_t b = positions[simplified[i + (j + 1) % 3]];
      if(a != b)
        required.erase({std::min(a, b), std::max(a, b)});
      }
    }
  return required.empty();
  }

MaterialContours Builder::materialContours(const Indices& indices, const SheetBoundary& open) const {
  MaterialContours materials;
  for(size_t i = 0; i < indices.size(); i += 3) {
    auto& edges = materials[wedges[indices[i]].material];
    for(size_t j = 0; j < 3; ++j)
      addEdge(edges, positions[indices[i+j]], positions[indices[i+(j+1)%3]]);
    }
  for(auto& [id, edges] : materials) {
    discardInteriorEdges(edges);
    for(const auto& [edge, state] : open)
      edges.erase(edge);
    }
  return materials;
  }

struct ContourPoint {
  uint32_t next = NoGroup;
  size_t incoming = 0, outgoing = 0;
  };

std::map<uint32_t, ContourPoint> contourPoints(const Boundary& edges) {
  std::map<uint32_t, ContourPoint> points;
  for(const auto& [edge, count] : edges) {
    const uint32_t from = edge[count < 0], to = edge[count > 0];
    const size_t multiplicity = size_t(std::abs(count));
    points[from].next = to;
    points[from].outgoing += multiplicity;
    points[to].incoming += multiplicity;
    }
  return points;
  }

float Builder::materialError(const MaterialContours& original, const Indices& simplified, const SheetBoundary& open) const {
  for(size_t i = 0; i < simplified.size(); i += 3) {
    const auto material = materials[simplified[i]];
    if(material != materials[simplified[i+1]] || material != materials[simplified[i+2]])
      return Infinity;
    }

  const auto replacement = materialContours(simplified, open);
  std::map<uint32_t, std::set<uint32_t>> surviving;
  for(uint32_t wedge : simplified)
    surviving[wedges[wedge].material].insert(positions[wedge]);

  double error = 0;
  for(const auto& [material, edges] : original) {
    const auto target = replacement.find(material);
    if(edges.empty() && target == replacement.end())
      return Infinity;

    const auto points = contourPoints(edges);
    const auto& kept = surviving[material];
    std::set<uint32_t> removed;
    for(const auto& [point, links] : points) {
      if(kept.contains(point))
        continue;
      if(links.incoming != 1 || links.outgoing != 1)
        return Infinity;
      removed.insert(point);
      }

    // A replacement edge is a chord of its old contour run. The farthest old
    // vertex bounds the motion of the entire run under projection onto the chord.
    Boundary contracted;
    Indices run;
    for(const auto& [edge, count] : edges) {
      const uint32_t from = edge[count < 0];
      if(!kept.contains(from))
        continue;
      uint32_t to = edge[count > 0];
      run.clear();
      while(!kept.contains(to)) {
        if(!removed.erase(to))
          return Infinity;
        run.push_back(to);
        to = points.at(to).next;
        }
      if(from != to)
        contracted[{std::min(from, to), std::max(from, to)}] += from < to ? std::abs(count) : -std::abs(count);
      for(uint32_t point : run)
        error = std::max(error, distanceToSegment(wedges[point].position, wedges[from].position, wedges[to].position));
      }

    // A circuit that loses all of its vertices can disappear only at an error
    // covering its size. Half its perimeter bounds its diameter.
    while(!removed.empty()) {
      const uint32_t first = *removed.begin();
      uint32_t point = first;
      double perimeter = 0;
      do {
        if(!removed.erase(point))
          return Infinity;
        const uint32_t next = points.at(point).next;
        perimeter += distance(wedges[point].position, wedges[next].position);
        point = next;
        } while(point != first);
      error = std::max(error, perimeter * 0.5);
      }

    discardInteriorEdges(contracted);
    if(target == replacement.end() ? !contracted.empty() : contracted != target->second)
      return Infinity;
    }
  return enclosingRadius(error);
  }

float Builder::foldError(const Indices& original, const Indices& simplified) const {
  using Face = std::array<uint32_t, 3>;
  const auto face = [&](const Indices& indices, size_t at) {
    Face triangle = {positions[indices[at]], positions[indices[at+1]], positions[indices[at+2]]};
    std::ranges::rotate(triangle, std::ranges::min_element(triangle));
    return triangle;
    };

  // Opposing faces can lose visible area with no movement of a directed open
  // edge. Find their positions before comparing oriented faces with the cut.
  const size_t count = original.size()/3;
  std::vector<Face> faces;
  faces.reserve(count);
  std::vector<std::array<double, 3>> normals;
  normals.reserve(count);
  std::map<Edge, std::vector<size_t>> incident;
  for(size_t i = 0; i < count; ++i) {
    const auto triangle = face(original, i*3);
    const auto& a = wedges[triangle[0]].position;
    const auto& b = wedges[triangle[1]].position;
    const auto& c = wedges[triangle[2]].position;
    const double ux = double(b[0])-a[0], uy = double(b[1])-a[1], uz = double(b[2])-a[2];
    const double vx = double(c[0])-a[0], vy = double(c[1])-a[1], vz = double(c[2])-a[2];
    faces.push_back(triangle);
    normals.push_back({uy*vz-uz*vy, uz*vx-ux*vz, ux*vy-uy*vx});
    for(size_t k = 0; k < 3; ++k) {
      const auto [from, to] = std::minmax(triangle[k], triangle[(k+1)%3]);
      incident[{from, to}].push_back(i);
      }
    }

  std::vector<bool> folded(count);
  for(const auto& [edge, adjacent] : incident) {
    for(size_t a = 0; a < adjacent.size(); ++a) {
      const auto& x = normals[adjacent[a]];
      for(size_t b = a+1; b < adjacent.size(); ++b) {
        const auto& y = normals[adjacent[b]];
        if(x[0]*y[0] + x[1]*y[1] + x[2]*y[2] < 0)
          folded[adjacent[a]] = folded[adjacent[b]] = true;
        }
      }
    }
  if(std::ranges::none_of(folded, [](bool b) { return b; }))
    return 0;

  std::set<Face> kept;
  for(size_t i = 0; i < simplified.size(); i += 3)
    kept.insert(face(simplified, i));

  // Join adjacent changed faces and measure each lost patch. The box
  // diagonal also covers a sheet whose two windings cancel its perimeter.
  std::vector<size_t> parent(count);
  std::iota(parent.begin(), parent.end(), size_t(0));
  const auto root = [&](size_t i) {
    while(parent[i] != i) {
      parent[i] = parent[parent[i]];
      i = parent[i];
      }
    return i;
    };
  for(size_t i = 0; i < count; ++i)
    folded[i] = folded[i] && !kept.contains(faces[i]);
  for(const auto& [edge, adjacent] : incident) {
    const auto first = std::ranges::find_if(adjacent, [&](size_t i) { return folded[i]; });
    if(first != adjacent.end())
      for(auto next = first+1; next != adjacent.end(); ++next)
        if(folded[*next])
          parent[root(*next)] = root(*first);
    }

  struct Bounds {
    Point min = { Infinity,  Infinity,  Infinity};
    Point max = {-Infinity, -Infinity, -Infinity};
    double perimeter = 0;
    };
  std::vector<Bounds> patches(count);
  for(size_t i = 0; i < count; ++i) {
    if(!folded[i])
      continue;
    auto& patch = patches[root(i)];
    for(const auto id : faces[i]) {
      const auto& point = wedges[id].position;
      for(size_t k = 0; k < 3; ++k) {
        patch.min[k] = std::min(patch.min[k], point[k]);
        patch.max[k] = std::max(patch.max[k], point[k]);
        }
      }
    }
  for(const auto& [edge, adjacent] : incident) {
    const auto changed = [&](size_t i) { return folded[i]; };
    if(std::ranges::count_if(adjacent, changed)==1) {
      const auto i = *std::ranges::find_if(adjacent, changed);
      patches[root(i)].perimeter += distance(wedges[edge[0]].position, wedges[edge[1]].position);
      }
    }
  double error = 0;
  for(const auto& patch : patches)
    if(patch.min[0] != Infinity)
      error = std::max({error, distance(patch.min, patch.max), patch.perimeter*0.5});
  return enclosingRadius(error);
  }

bool Builder::retainsFoliageBoundary(const Indices& original, const Indices& simplified,
                                     const Boundary& open, const Boundary& replacement,
                                     const std::vector<uint8_t>& locks) const {
  const auto locked = [&](uint32_t id) { return (locks[id] & meshopt_SimplifyVertex_Lock) != 0; };
  std::set<uint32_t> required;
  for(uint32_t wedge : original)
    if(locked(wedge))
      required.insert(wedge);
  for(uint32_t wedge : simplified)
    required.erase(wedge);
  if(!required.empty())
    return false;
  for(const auto& [edge, winding] : open) {
    if(!locked(edge[0]) || !locked(edge[1]))
      continue;
    const auto found = replacement.find(edge);
    if(found == replacement.end() || found->second != winding)
      return false;
    }
  return true;
  }

// PreserveArea's free-border expansion follows meshoptimizer v1.3 dilateBorders.
// The replacement gets its own positions, and a group with unsafe expansion stays fine.
bool Builder::dilateBorders(const Indices& original, const Indices& simplified, const Boundary& open,
                            const Boundary& replacement, const std::vector<uint8_t>& locks,
                            float budget, BorderMoves& moves, float& dilation) const {
  struct Offset { Vector direction{}; double length = 0; };
  std::map<uint32_t, Offset> offsets;
  double perimeter = 0;
  // A triangulated opaque shoot can gain border-incident faces while
  // shrinking overall. Use the foliage surface itself to measure that loss.
  const bool preserveSurfaceArea = !result.skin.empty();
  const auto locked = [&](uint32_t id) { return (locks[id] & meshopt_SimplifyVertex_Lock) != 0; };
  const auto measure = [&](const Indices& indices, const Boundary& border, bool accumulate) {
    double area = 0;
    for(size_t i = 0; i < indices.size(); i += 3) {
      bool touchesBorder = false;
      for(size_t corner = 0; corner < 3; ++corner) {
        const uint32_t a = positions[indices[i + corner]];
        const uint32_t b = positions[indices[i + (corner + 1) % 3]];
        const uint32_t c = positions[indices[i + (corner + 2) % 3]];
        const auto edge = border.find({std::min(a,b), std::max(a,b)});
        if(edge == border.end() || edge->second != (a < b ? 1 : -1) || (locked(a) && locked(b)))
          continue;
        touchesBorder = true;
        if(!accumulate)
          continue;
        const auto ab = delta(wedges[b].position, wedges[a].position);
        auto ca = delta(wedges[a].position, wedges[c].position);
        const double edgeSquared = dot(ab, ab);
        if(edgeSquared == 0)
          continue;
        const double projection = dot(ca, ab) / edgeSquared;
        for(size_t axis = 0; axis < 3; ++axis)
          ca[axis] -= ab[axis] * projection;
        const double outwardLength = std::sqrt(dot(ca, ca));
        if(outwardLength == 0)
          continue;
        const double length = std::sqrt(edgeSquared);
        perimeter += preserveSurfaceArea && (locked(a) || locked(b)) ? length * 0.5 : length;
        for(uint32_t point : {a, b}) {
          if(locked(point))
            continue;
          auto& offset = offsets[point];
          offset.length += length;
          for(size_t axis = 0; axis < 3; ++axis)
            offset.direction[axis] += ca[axis] * (length / outwardLength);
          }
        }
      if(touchesBorder || preserveSurfaceArea) {
        const auto n = normal(wedges[indices[i]].position, wedges[indices[i+1]].position, wedges[indices[i+2]].position);
        area += 0.5 * std::sqrt(dot(n,n));
        }
      }
    return area;
    };
  const double oldArea = measure(original, open, false);
  const double newArea = measure(simplified, replacement, true);
  if(newArea >= oldArea)
    return true;
  if(newArea < oldArea * 0.25 || perimeter == 0)
    return false;

  const double expansion = (oldArea - newArea) / perimeter;
  for(auto& [id, offset] : offsets) {
    auto& n = offset.direction;
    for(double& axis : n)
      axis /= offset.length;
    const double miter = expansion / std::max(0.15, dot(n,n));
    const auto& before = wedges[id].position;
    Point after;
    for(size_t axis = 0; axis < 3; ++axis)
      after[axis] = float(double(before[axis]) + n[axis] * miter);
    const double shift = distance(before, after);
    if(shift > budget)
      return false;
    if(shift > 0)
      moves.emplace(id, after);
    dilation = std::max(dilation, enclosingRadius(shift));
    }
  const auto after = [&](uint32_t wedge) -> const Point& {
    const auto moved = moves.find(positions[wedge]);
    return moved == moves.end() ? wedges[wedge].position : moved->second;
    };
  for(size_t i = 0; i < simplified.size(); i += 3) {
    const auto a = simplified[i], b = simplified[i+1], c = simplified[i+2];
    const auto before = normal(wedges[a].position, wedges[b].position, wedges[c].position);
    if(dot(before,before) > 0 && dot(before, normal(after(a), after(b), after(c))) <= 0)
      return false;
    }
  return true;
  }

void Builder::applyBorderMoves(Indices& simplified, const BorderMoves& moves, std::vector<uint8_t>& nextFixed) {
  std::map<uint32_t,uint32_t> newWedge, newPosition;
  for(uint32_t& id : simplified) {
    const uint32_t p = positions[id];
    const auto moved = moves.find(p);
    if(moved == moves.end())
      continue;
    const uint32_t next = offset(wedges.size());
    const auto [it, inserted] = newWedge.try_emplace(id, next);
    if(inserted) {
      auto wedge = wedges[id];
      auto vertex = result.vertices[wedge.vertex];
      if(!result.skin.empty()) {
        const auto binding = result.skin[wedge.vertex];
        result.skin.push_back(binding);
        }
      vertex.position = wedge.position = moved->second;
      wedge.vertex = offset(result.vertices.size());
      result.vertices.push_back(vertex);
      wedges.push_back(wedge);
      materials.push_back(wedge.material);
      positions.push_back(newPosition.try_emplace(p, next).first->second);
      nextFixed.push_back(0);
      }
    id = it->second;
    }
  }

void Builder::finishGroup(const Indices& clusters, const std::vector<uint8_t>& locks,
                          Indices& pending, std::vector<uint8_t>& nextFixed) {
  Indices original;
  for(uint32_t id : clusters)
    appendIndices(original, result.clusters[id], false);

  const bool foliage = profile != Profile::World;
  const bool keepOpen = !foliage && variant != CensusVariant::NoOpenBorder && variant != CensusVariant::NoBoundaries;
  const auto foliageOpen = foliage ? openBoundary(original) : Boundary{};
  const auto open = foliage ? SheetBoundary{} : sheetBoundary(original);
  const auto material = wedges[original.front()].material;
  const bool mixed = std::ranges::any_of(original, [&](uint32_t id) { return wedges[id].material != material; });
  const auto contours = mixed ? materialContours(original, open) : MaterialContours{};
  if(scratchGroupLocks.size() < wedges.size())
    scratchGroupLocks.resize(wedges.size(), 0);
  if(scratchPosLocks.size() < wedges.size())
    scratchPosLocks.resize(wedges.size(), 0);
  struct ScratchLockGuard {
    std::vector<uint8_t>& groupLocks;
    std::vector<uint8_t>& posLocks;
    const std::vector<uint8_t>& roundLocks;
    Indices& touchedGroupLocks;
    Indices& touchedPosLocks;

    ScratchLockGuard(std::vector<uint8_t>& groupLocks, std::vector<uint8_t>& posLocks,
                     const std::vector<uint8_t>& roundLocks,
                     Indices& touchedGroupLocks, Indices& touchedPosLocks) noexcept
      : groupLocks(groupLocks), posLocks(posLocks), roundLocks(roundLocks),
        touchedGroupLocks(touchedGroupLocks), touchedPosLocks(touchedPosLocks) {}
    ScratchLockGuard(const ScratchLockGuard&) = delete;
    ScratchLockGuard& operator=(const ScratchLockGuard&) = delete;
    ScratchLockGuard(ScratchLockGuard&&) = delete;
    ScratchLockGuard& operator=(ScratchLockGuard&&) = delete;
    ~ScratchLockGuard() noexcept {
      for(uint32_t idx : touchedGroupLocks)
        groupLocks[idx] = idx < roundLocks.size() ? roundLocks[idx] : uint8_t(0);
      touchedGroupLocks.clear();
      for(uint32_t idx : touchedPosLocks)
        posLocks[idx] = 0;
      touchedPosLocks.clear();
      }
    };
  ScratchLockGuard lockGuard(scratchGroupLocks, scratchPosLocks, locks,
                             scratchTouchedGroupLocks, scratchTouchedPosLocks);
  const auto touchPosLock = [&](uint32_t idx, uint8_t mask) {
    if(mask != 0 && (scratchPosLocks[idx] & mask) != mask) {
      if(scratchPosLocks[idx] == 0)
        scratchTouchedPosLocks.push_back(idx);
      scratchPosLocks[idx] |= mask;
      }
    };
  const auto touchGroupLock = [&](uint32_t idx, uint8_t mask) {
    if((scratchGroupLocks[idx] & mask) != mask) {
      scratchTouchedGroupLocks.push_back(idx);
      scratchGroupLocks[idx] |= mask;
      }
    };

  if(keepOpen)
    for(const auto& [edge, state] : open)
      for(uint32_t position : edge)
        touchPosLock(position, meshopt_SimplifyVertex_Lock);

  // Keep contour junctions. Degree-two bends can move along their own seam.
  for(const auto& [id, edges] : contours)
    for(const auto& [position, links] : contourPoints(edges))
      if(links.incoming != 1 || links.outgoing != 1)
        touchPosLock(position, meshopt_SimplifyVertex_Lock);
  if(foliage)
    for(const auto& [position, links] : contourPoints(foliageOpen))
      if(links.incoming != 1 || links.outgoing != 1)
        touchPosLock(position, meshopt_SimplifyVertex_Lock);

  // Preserve attribute splits within each material. Across materials, the
  // tag check pairs wedges without requiring the two charts to share attributes.
  if(variant != CensusVariant::NoAttributeSeams) {
    const uint8_t lockFlag = foliage ? uint8_t(meshopt_SimplifyVertex_Lock) : uint8_t(meshopt_SimplifyVertex_Protect);
    if(!mixed) {
      if(scratchChartStamp.size() < wedges.size()) {
        scratchChartStamp.resize(wedges.size(), 0);
        scratchChartWedge.resize(wedges.size(), 0);
        }
      if(scratchChartGen == std::numeric_limits<uint32_t>::max()) {
        std::fill(scratchChartStamp.begin(), scratchChartStamp.end(), uint32_t(0));
        scratchChartGen = 1;
        }
      else {
        ++scratchChartGen;
        }
      for(uint32_t wedge : original) {
        const uint32_t pos = positions[wedge];
        if(scratchChartStamp[pos] != scratchChartGen) {
          scratchChartStamp[pos] = scratchChartGen;
          scratchChartWedge[pos] = wedge;
          }
        else if(wedges[wedge].attributes != wedges[scratchChartWedge[pos]].attributes) {
          touchPosLock(pos, lockFlag);
          }
        }
      }
    else {
      const size_t minSlots = std::max<size_t>(16, original.size() * 2);
      const size_t cap = std::bit_ceil(minSlots);
      if(scratchMixedCharts.size() < cap)
        scratchMixedCharts.resize(cap);
      if(scratchMixedChartGen == std::numeric_limits<uint32_t>::max()) {
        for(auto& slot : scratchMixedCharts)
          slot.stamp = 0;
        scratchMixedChartGen = 1;
        }
      else {
        ++scratchMixedChartGen;
        }
      const size_t mask = scratchMixedCharts.size() - 1;
      for(uint32_t wedge : original) {
        const uint32_t pos = positions[wedge];
        const uint32_t mat = materials[wedge];
        uint64_t h = (uint64_t(pos) << 32) | uint64_t(mat);
        h ^= h >> 30;
        h *= 0xbf58476d1ce4e5b9ull;
        h ^= h >> 27;
        h *= 0x94d049bb133111ebull;
        h ^= h >> 31;
        size_t idx = static_cast<size_t>(h) & mask;
        while(true) {
          auto& slot = scratchMixedCharts[idx];
          if(slot.stamp != scratchMixedChartGen) {
            slot = {scratchMixedChartGen, pos, mat, wedge};
            break;
            }
          if(slot.pos == pos && slot.mat == mat) {
            if(wedges[wedge].attributes != wedges[slot.wedge].attributes)
              touchPosLock(pos, lockFlag);
            break;
            }
          idx = (idx + 1) & mask;
          }
        }
      }
    }
  for(uint32_t wedge : original)
    touchGroupLock(wedge, scratchPosLocks[positions[wedge]]);
  if(foliage)
    for(uint32_t wedge : original)
      touchGroupLock(positions[wedge], scratchGroupLocks[wedge]);

  Indices simplified(original.size());
  float error = 0, positionError = 0;
  constexpr std::array<float, AttributeWeightsCm.size()> ZeroWeights{};
  const auto& weights = variant == CensusVariant::PositionsOnly ? ZeroWeights : AttributeWeightsCm;
  const unsigned options = meshopt_SimplifySparse | meshopt_SimplifyPreserveFolds |
                           meshopt_SimplifyPermissive;
  simplified.resize(meshopt_simplifyWithAbsoluteAttributes(simplified.data(), original.data(), original.size(),
                      wedges.front().position.data(), wedges.size(), sizeof(Wedge),
                      wedges.front().attributes.data(), sizeof(Wedge), weights.data(), weights.size(),
                      scratchGroupLocks.data(), mixed ? materials.data() : nullptr, (original.size() / 6) * 3,
                      options, &error, &positionError));

  StopReason stop = StopReason::Count;
  float seamError = 0, dilation = 0;
  BorderMoves moves;
  if(simplified.empty() || simplified.size() >= original.size() ||
     (variant != CensusVariant::AnyReduction && simplified.size() * 100 > original.size() * 85)) {
    stop = StopReason::Reduction;
    }
  else if(foliage) {
    const auto replacementOpen = openBoundary(simplified);
    seamError = materialError({{material, foliageOpen}}, simplified, {});
    if(!std::isfinite(seamError))
      stop = StopReason::Material;
    else if(!retainsLocks(original, simplified, locks) ||
            !retainsFoliageBoundary(original, simplified, foliageOpen, replacementOpen, scratchGroupLocks))
      stop = StopReason::Boundary;
    else if(!dilateBorders(original, simplified, foliageOpen, replacementOpen, scratchGroupLocks,
                           std::max({error, positionError, seamError}), moves, dilation))
      stop = StopReason::Area;
    }
  else {
    const auto replacementOpen = sheetBoundary(simplified);
    if(mixed)
      seamError = materialError(contours, simplified, replacementOpen);
    if(!std::isfinite(seamError))
      stop = StopReason::Material;
    else if((keepOpen && open != replacementOpen) || !retainsLocks(original, simplified, locks) ||
            (variant != CensusVariant::NoBoundaries && !retainsPinnedEdges(original, simplified)))
      stop = StopReason::Boundary;
    }

  auto group = groupBounds(clusters);
  const uint32_t groupId = offset(result.groups.size());
  const float localPositionError = positionError;
  float coverageError = 0, childCoverageError = 0;
  for(uint32_t id : clusters) {
    const uint32_t child = result.clusters[id].refinedGroup;
    if(child != NoGroup) {
      childCoverageError = std::max(childCoverageError, coverageErrors[child]);
      if(stats)
        positionError = std::max(positionError, stats->positionErrorCm[child]);
      }
    result.clusters[id].parentGroup = groupId;
    }

  if(stop == StopReason::Count) {
    const float shapeError = std::max(seamError, foldError(original, simplified));
    constexpr float RoundingGuard = 1.f + 8 * std::numeric_limits<float>::epsilon();
    if(foliage) {
      const float localError = std::max({error, result.skin.empty() ? positionError : localPositionError, shapeError});
      group.errorCm = enclosingRadius((double(group.errorCm) + localError +
                                      dilation) * RoundingGuard);
      applyBorderMoves(simplified, moves, nextFixed);
      }
    else {
      coverageError = enclosingRadius(double(childCoverageError) + shapeError);
      group.errorCm = std::max({group.errorCm, error, positionError, coverageError}) * RoundingGuard;
      }
    const size_t first = pending.size();
    clusterize(simplified, result.clusters[clusters.front()].level + 1, groupId, pending);
    if(foliage) {
      std::vector<Sphere> bothSides = {group.bounds};
      for(size_t i = first; i < pending.size(); ++i)
        bothSides.push_back(result.clusters[pending[i]].bounds);
      group.bounds = mergeSpheres(bothSides);
      }
    }
  else {
    group.errorCm = Infinity;
    positionError = Infinity;
    if(variant != CensusVariant::NoBoundaries)
      for(uint32_t wedge : original)
        nextFixed[positions[wedge]] = meshopt_SimplifyVertex_Lock;
    if(stats) {
      ++stats->stoppedGroups[size_t(stop)];
      stats->stoppedTriangles[size_t(stop)] += original.size() / 3;
      }
    }
  result.groups.push_back(group);
  coverageErrors.push_back(coverageError);
  if(stats) {
    stats->positionErrorCm.push_back(positionError);
    if(foliage)
      stats->dilationCm.push_back(stop == StopReason::Count ? dilation : 0.f);
    }
  }

Graph Builder::finish() {
  std::vector<uint8_t> nextFixed;
  while(!live.empty()) {
    const auto partitions = partition();
    const auto locks = lockBoundary(partitions);
    scratchGroupLocks = locks;
    scratchPosLocks.assign(wedges.size(), 0);
    Indices pending;
    // Keep both simplification and boundary validation on the same round's locks.
    nextFixed = fixed;
    for(const auto& group : partitions)
      finishGroup(group, locks, pending, nextFixed);
    fixed.swap(nextFixed);
    live.swap(pending);
    }
  return std::move(result);
  }

}

size_t Graph::byteSize() const {
  static_assert(sizeof(Vertex) == 36 && sizeof(Cluster) == 48 && sizeof(Group) == 20 && sizeof(Skin) == 8);
  return vertices.size() * sizeof(Vertex) + vertexIndices.size() * sizeof(uint32_t) + indices.size() +
         clusters.size() * sizeof(Cluster) + groups.size() * sizeof(Group) + skin.size() * sizeof(Skin);
  }

Graph build(std::span<const Vertex> vertices, std::span<const Triangle> triangles, std::span<const uint8_t> boundary,
            std::span<const Edge> pinnedEdges) {
  return Builder(vertices, triangles, boundary, nullptr, CensusVariant::Normal, Profile::World, {}, pinnedEdges).finish();
  }

Graph buildWithStats(std::span<const Vertex> vertices, std::span<const Triangle> triangles,
                     std::span<const uint8_t> boundary, BuildStats& stats, CensusVariant variant,
                     std::span<const Edge> pinnedEdges) {
  stats = {};
  return Builder(vertices, triangles, boundary, &stats, variant, Profile::World, {}, pinnedEdges).finish();
  }

Graph buildFoliage(std::span<const Vertex> vertices, std::span<const Triangle> triangles,
                   std::span<const uint8_t> boundary, BuildStats& stats, bool logical128, std::span<const Skin> skin) {
  stats = {};
  const auto profile = logical128 ? Profile::Foliage128 : Profile::Foliage64;
  return Builder(vertices, triangles, boundary, &stats, CensusVariant::Normal, profile, skin).finish();
  }

float projectError(const Group& group, const View& view) {
  const float x = group.bounds.center[0] - view.camera[0];
  const float y = group.bounds.center[1] - view.camera[1];
  const float z = group.bounds.center[2] - view.camera[2];
  if(view.farDepth > 0.f) {
    // Projection error only bounds surfaces that survive clipping on both sides of the transition.
    // An ancestor sphere encloses its transition spheres, so intersections refine the same cut.
    const float depth = x*view.forward[0] + y*view.forward[1] + z*view.forward[2];
    if(depth + group.bounds.radius >= view.farDepth - view.farGuard &&
       depth - group.bounds.radius <= view.farDepth + view.farGuard)
      return Infinity;
    }
  const float nearDistance = std::max(std::sqrt(x*x + y*y + z*z) - group.bounds.radius, 1.f);
  return group.errorCm / nearDistance * (0.5f * std::abs(view.verticalProjection) * view.viewportHeight);
  }

std::vector<uint32_t> selectCut(const Graph& graph, const View& view, float thresholdPx) {
  Indices selected;
  const bool degenerateView = !(view.viewportHeight > 0.f) || !(std::abs(view.verticalProjection) > 0.f);
  for(uint32_t i = 0; i < graph.clusters.size(); ++i) {
    const auto& cluster = graph.clusters[i];
    const auto& parent = graph.groups[cluster.parentGroup];
    if(degenerateView || !(thresholdPx > 0.f)) {
      if(cluster.refinedGroup == NoGroup)
        selected.push_back(i);
      continue;
      }
    if(thresholdPx == Infinity) {
      if(parent.errorCm == Infinity)
        selected.push_back(i);
      continue;
      }

    const float ownError = cluster.refinedGroup == NoGroup ? 0.f : projectError(graph.groups[cluster.refinedGroup], view);
    if(ownError <= thresholdPx && (parent.errorCm == Infinity || projectError(parent, view) > thresholdPx))
      selected.push_back(i);
    }
  return selected;
  }

ProxyCut selectProxyCut(std::span<const Cluster> clusters, std::span<const Group> groups,
                        const ProxyBudget& budget, std::span<const uint8_t> blockedGroups) {
  ProxyCut out;
  if(clusters.empty() || groups.empty())
    return out;

  const auto isBlocked = [&](uint32_t groupId) -> bool {
    return groupId < blockedGroups.size() && blockedGroups[groupId] != 0;
    };
  const auto skippedCluster = [&](const Cluster& c) -> bool {
    return c.level != 0 && c.refinedGroup != NoGroup && isBlocked(c.refinedGroup);
    };
  const auto effectiveParentError = [&](const Cluster& c) -> float {
    if(c.parentGroup >= groups.size() || isBlocked(c.parentGroup))
      return Infinity;
    return groups[c.parentGroup].errorCm;
    };
  const auto ownError = [&](const Cluster& c) -> float {
    if(c.refinedGroup == NoGroup || c.refinedGroup >= groups.size())
      return 0.f;
    return groups[c.refinedGroup].errorCm;
    };

  for(const auto& c : clusters)
    if(c.level == 0)
      out.l0Triangles += c.triangleCount;
  if(out.l0Triangles == 0)
    return out;

  const float minErr = std::isfinite(budget.minErrorCm) ? std::max(0.f, budget.minErrorCm) : 0.f;
  const float maxErr = std::isnan(budget.maxErrorCm) ? Infinity : std::max(minErr, budget.maxErrorCm);
  const float ratio  = std::isfinite(budget.targetRatio) ? std::clamp(budget.targetRatio, 0.f, 1.f) : 0.05f;
  const size_t targetTris = std::max(budget.minTriangles,
                                     size_t(std::ceil(double(out.l0Triangles) * double(ratio))));

  std::vector<float> candidates;
  candidates.push_back(minErr);
  for(const auto& c : clusters) {
    if(skippedCluster(c))
      continue;
    const float pe = effectiveParentError(c);
    if(std::isfinite(pe) && pe > minErr && pe <= maxErr)
      candidates.push_back(pe);
    }
  std::sort(candidates.begin(), candidates.end());
  candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
  if(std::isinf(maxErr))
    candidates.push_back(Infinity);

  const auto inCut = [&](const Cluster& c, float threshold) -> bool {
    if(skippedCluster(c))
      return false;
    const float pe = effectiveParentError(c);
    if(std::isinf(threshold))
      return std::isinf(pe);
    return ownError(c) <= threshold && (std::isinf(pe) || pe > threshold);
    };

  const auto countTris = [&](float threshold) -> size_t {
    size_t total = 0;
    for(const auto& c : clusters)
      if(inCut(c, threshold))
        total += c.triangleCount;
    return total;
    };

  // Every accepted DAG group replacement strictly shrinks triangle count, so countTris(T)
  // is monotonically non-increasing in T. Find the smallest T meeting targetTris.
  size_t lo = 0;
  size_t hi = candidates.size() - 1;
  if(countTris(candidates[hi]) > targetTris) {
    lo = hi;
    } else {
    while(lo < hi) {
      const size_t mid = lo + (hi - lo) / 2;
      if(countTris(candidates[mid]) <= targetTris)
        hi = mid;
      else
        lo = mid + 1;
      }
    }

  out.selectedErrorCm = candidates[lo];
  for(uint32_t i = 0; i < clusters.size(); ++i) {
    if(inCut(clusters[i], out.selectedErrorCm)) {
      out.clusters.push_back(i);
      out.proxyTriangles += clusters[i].triangleCount;
      }
    }
  return out;
  }

}
