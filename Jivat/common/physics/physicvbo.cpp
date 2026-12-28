#include "physicvbo.h"
#include "loadprobe.h"

#include "graphics/mesh/submesh/packedmesh.h"
#include "collisionworld.h"

#include <Jolt/Geometry/RayTriangle.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <future>
#include <limits>
#include <stdexcept>

namespace {
  // Jolt quantizes each mesh over its complete referenced vertex bounds. Keep
  // the diagonal below 256 m so the vertex rounding error is below 0.0611 mm.
  constexpr float maxMeshDiagonal = 256.f;

  using MeshTriangle = PhysicVbo::SplitBuffers::Triangle;
  using MeshTriangles = std::vector<MeshTriangle>;

  constexpr float maxTriangleEdge = 4.f;

  float longestEdgeSquared(const std::vector<JPH::Vec3>& vertices, const JPH::IndexedTriangleNoMaterial& triangle) {
    const auto* index=triangle.mIdx;
    return std::max({(vertices[index[1]]-vertices[index[0]]).LengthSq(),
                     (vertices[index[2]]-vertices[index[1]]).LengthSq(),
                     (vertices[index[0]]-vertices[index[2]]).LengthSq()});
    }

  void splitTriangles(PhysicVbo::SplitBuffers& buffers) {
    auto& vertices=buffers.vertices;
    auto& triangles=buffers.triangles;
    auto& midpoints=buffers.vertexMap;
    midpoints.ClearAndKeepMemory();
    for(size_t i=0;i<triangles.size();) {
      const auto source=triangles[i];
      const auto* index=source.triangle.mIdx;
      size_t edge=0;
      float lengthSquared=0;
      for(size_t e=0;e<3;++e) {
        const float length=(vertices[index[(e+1)%3]]-vertices[index[e]]).LengthSq();
        if(length>lengthSquared) {lengthSquared=length;edge=e;}
        }
      if(lengthSquared<=maxTriangleEdge*maxTriangleEdge) {
        ++i;
        continue;
        }
      const auto a=index[edge],b=index[(edge+1)%3],c=index[(edge+2)%3];
      const uint64_t key=(uint64_t(std::min(a,b))<<32)|std::max(a,b);
      auto [entry,inserted]=midpoints.try_emplace(key,uint32_t(vertices.size()));
      if(inserted)
        vertices.push_back((vertices[a]+vertices[b])*.5f);
      const auto midpoint=entry->second;
      triangles[i]={{a,midpoint,c},source.sourceId,source.order};
      triangles.push_back({{midpoint,b,c},source.sourceId,source.order});
      }
    }

  // Compare cyclic rotations only: opposite triangle winding remains distinct.
  bool cyclicDuplicate(const std::vector<JPH::Vec3>& vertices, const std::vector<uint32_t>& indices,
                       uint32_t a, uint32_t b) {
    for(size_t rotation=0;rotation<3;++rotation) {
      bool equal = true;
      for(size_t v=0;v<3;++v)
        equal &= vertices[indices[3*size_t(a)+v]]==vertices[indices[3*size_t(b)+(v+rotation)%3]];
      if(equal)
        return true;
      }
    return false;
    }

  uint64_t triangleHash(const std::vector<JPH::Vec3>& vertices, const std::vector<uint32_t>& indices, uint32_t triangle) {
    std::array<uint32_t,9> bits;
    for(size_t v=0;v<3;++v) {
      const auto& point = vertices[indices[3*size_t(triangle)+v]];
      for(JPH::uint axis=0;axis<3;++axis) {
        const float value = point[axis];
        bits[3*v+axis] = std::bit_cast<uint32_t>(value==0.f ? 0.f : value);
        }
      }
    auto canonical = bits;
    for(size_t rotation=1;rotation<3;++rotation) {
      std::array<uint32_t,9> rotated;
      for(size_t component=0;component<9;++component)
        rotated[component] = bits[(component+3*rotation)%9];
      if(rotated<canonical)
        canonical = rotated;
      }
    uint64_t hash = 14695981039346656037ULL;
    for(auto component:canonical) {
      hash ^= component;
      hash *= 1099511628211ULL;
      }
    return hash;
    }

  JPH::AABox meshBounds(const std::vector<JPH::Vec3>& vertices, const MeshTriangles& triangles,
                       size_t first, size_t last) {
    JPH::AABox bounds;
    for(size_t i=first;i<last;++i)
      for(auto index:triangles[i].triangle.mIdx)
        bounds.Encapsulate(vertices[index]);
    return bounds;
    }

  // Sibling meshes on the same task reuse storage until the compound is built.
  struct MeshScratch {
    JPH::MeshShapeSettings settings;
    JPH::UnorderedMap<uint32_t,uint32_t> vertexMap;
    };

  JPH::ShapeRefC createMesh(const std::vector<JPH::Vec3>& vertices, MeshTriangles& triangles,
                           size_t first, size_t last, JPH::Vec3Arg origin, MeshScratch& scratch) {
    // Retain the original triangle order inside each child. The segment remains
    // independent of child indices and Jolt's internal triangle reordering.
    std::sort(triangles.begin()+MeshTriangles::difference_type(first),
              triangles.begin()+MeshTriangles::difference_type(last),[](const auto& a, const auto& b) {
      return a.order<b.order;
      });

    auto& settings=scratch.settings;
    auto& localVertices=settings.mTriangleVertices;
    auto& localTriangles=settings.mIndexedTriangles;
    auto& vertexMap=scratch.vertexMap;
    settings.ClearCachedResult();
    localVertices.clear();
    localTriangles.clear();
    vertexMap.ClearAndKeepMemory();
    const auto estimate=std::min(vertices.size(),last-first);
    localVertices.reserve(estimate);
    localTriangles.reserve(last-first);
    vertexMap.reserve(uint32_t(estimate));
    for(size_t i=first;i<last;++i) {
      const auto& triangle = triangles[i].triangle;
      uint32_t indices[3];
      for(size_t v=0;v<3;++v) {
        const auto index = triangle.mIdx[v];
        auto [entry,inserted] = vertexMap.try_emplace(index,uint32_t(localVertices.size()));
        if(inserted) {
          const auto point = vertices[index]-origin;
          localVertices.emplace_back(point.GetX(),point.GetY(),point.GetZ());
          }
        indices[v] = entry->second;
        }
      localTriangles.emplace_back(indices[0],indices[1],indices[2],0,triangles[i].sourceId);
      }

    // Filling the lists directly bypasses the sanitizing constructor.
    settings.Sanitize();
    settings.mPerTriangleUserData = true;
    if(settings.mIndexedTriangles.empty())
      return nullptr;
    const auto result = settings.Create();
    if(result.HasError())
      throw std::runtime_error("Unable to build physics mesh: " + std::string(result.GetError().c_str()));
    return result.Get();
    }

  void addMeshChunks(const std::vector<JPH::Vec3>& vertices, MeshTriangles& triangles,
                     size_t first, size_t last, JPH::StaticCompoundShapeSettings& compound,
                     unsigned parallelDepth, MeshScratch& scratch) {
    const auto bounds = meshBounds(vertices,triangles,first,last);
    const auto extent = bounds.GetSize();
    if(extent.LengthSq()<=maxMeshDiagonal*maxMeshDiagonal || last-first==1) {
      // Integer translations do not lose mantissa bits when Jolt transforms a
      // query into this child's local space. Never split or duplicate a triangle,
      // including an individual triangle larger than the desired chunk bounds.
      const auto center = bounds.GetCenter();
      const auto origin = JPH::Vec3(std::floor(center.GetX()),std::floor(center.GetY()),std::floor(center.GetZ()));
      if(auto shape = createMesh(vertices,triangles,first,last,origin,scratch))
        compound.AddShape(origin,JPH::Quat::sIdentity(),shape.GetPtr());
      return;
      }

    const JPH::uint axis = extent.GetX()>=extent.GetY() && extent.GetX()>=extent.GetZ() ? 0u :
                           (extent.GetY()>=extent.GetZ() ? 1u : 2u);
    const size_t mid = first+(last-first)/2;
    auto centroid = [&](const MeshTriangle& triangle) {
      const auto* index = triangle.triangle.mIdx;
      return (vertices[index[0]][axis]+vertices[index[1]][axis]+vertices[index[2]][axis])/3.f;
      };
    std::nth_element(triangles.begin()+MeshTriangles::difference_type(first),
                     triangles.begin()+MeshTriangles::difference_type(mid),
                     triangles.begin()+MeshTriangles::difference_type(last),
                     [&](const MeshTriangle& a, const MeshTriangle& b) {
      const float ca = centroid(a);
      const float cb = centroid(b);
      return ca<cb || (ca==cb && a.order<b.order);
      });
    if(parallelDepth>0 && last-first>=16384) {
      // Each branch owns a disjoint triangle range and its child list. Merge in
      // the original order so parallel construction does not change child IDs.
      JPH::StaticCompoundShapeSettings left, right;
      auto ready = std::async(std::launch::async,[&] {
        MeshScratch leftScratch;
        addMeshChunks(vertices,triangles,first,mid,left,parallelDepth-1,leftScratch);
        });
      addMeshChunks(vertices,triangles,mid,last,right,parallelDepth-1,scratch);
      ready.get();
      compound.mSubShapes.insert(compound.mSubShapes.end(),left.mSubShapes.begin(),left.mSubShapes.end());
      compound.mSubShapes.insert(compound.mSubShapes.end(),right.mSubShapes.begin(),right.mSubShapes.end());
      }
    else {
      addMeshChunks(vertices,triangles,first,mid,compound,0,scratch);
      addMeshChunks(vertices,triangles,mid,last,compound,0,scratch);
      }
    }
  }

PhysicVbo::PhysicVbo(PackedMesh&& packed)
  :PhysicVbo(packed,std::move(packed.indices)) {
  }

PhysicVbo::PhysicVbo(const PackedMesh& packed, std::vector<uint32_t>&& indices)
  :PhysicVbo(packed.vertices) {
  id = std::move(indices);
  for(auto& i:packed.subMeshes)
    if(!i.material.disable_collision && i.iboLength>0) {
      addSegment(i.iboLength,i.iboOffset,i.material.group,nullptr);
      }
  for(size_t i=0;i<id.size();i+=3){
    std::swap(id[i+1],id[i+2]);
    }
  }

void PhysicVbo::appendVertices(std::vector<JPH::Vec3>& points, const Tempest::Matrix4x4& transform) const {
  std::vector<bool> used(vert.size(),false);
  for(const auto& segment:segments)
    for(size_t i=segment.off;i<segment.off+3*segment.size;++i) {
      const auto index = id[i];
      if(index>=vert.size() || used[index])
        continue;
      used[index] = true;
      auto point = CollisionWorld::toCentimeters(vert[index]);
      transform.project(point);
      points.push_back(CollisionWorld::toMeters(point));
      }
  }

PhysicVbo::PhysicVbo(const std::vector<Vertex>& v)
  :vStorage(v.size()), vert(vStorage) {
  for(size_t i=0;i<v.size();++i){
    vStorage[i] = CollisionWorld::toMeters(Tempest::Vec3(v[i].pos[0],v[i].pos[1],v[i].pos[2]));
    }
  }

PhysicVbo::PhysicVbo(const std::vector<JPH::Vec3>* v)
  :vert(*v) {
  }

void PhysicVbo::addIndex(const std::vector<uint32_t>& index, size_t iboOff, size_t iboLen, asset::MaterialGroup material) {
  addIndex(index,iboOff,iboLen,material,nullptr);
  }

void PhysicVbo::addIndex(const std::vector<uint32_t>& index, size_t iboOff, size_t iboLen, asset::MaterialGroup material,
                         const char* sector) {
  if(iboLen==0)
    return;

  size_t off = id.size();

  id.resize(off+iboLen);
  for(size_t i=0; i<iboLen; i+=3){
    id[off+i+0] = index[iboOff+i+0];
    id[off+i+1] = index[iboOff+i+2];
    id[off+i+2] = index[iboOff+i+1];
    }

  addSegment(iboLen,off,material,sector);
  }

void PhysicVbo::addSegment(size_t indexSize, size_t offset, asset::MaterialGroup material, const char* sector) {
  Segment sgm;
  sgm.off    = offset;
  sgm.size   = indexSize/3;
  sgm.mat    = material;
  sgm.sector = sector;
  segments.push_back(sgm);
  invalidateTriangles();
  }

void PhysicVbo::clearTriangles() {
  id.clear();
  segments.clear();
  // Avoid retaining the buckets of a duplicate-heavy mesh across refills.
  decltype(duplicateGroup)().swap(duplicateGroup);
  invalidateTriangles();
  }

void PhysicVbo::invalidateTriangles() {
  triangleDataReady = false;
  triangleSegments.clear();
  duplicateGroup.clear();
  rayDuplicates.clear();
  meshShape = nullptr;
  splitMeshShape = nullptr;
  }

void PhysicVbo::prepareTriangleData() const {
  if(triangleDataReady)
    return;
  triangleSegments.assign(id.size()/3,std::numeric_limits<uint32_t>::max());
  duplicateGroup.clear();
  rayDuplicates.clear();

  size_t triangleCount = 0;
  for(auto& segment:segments)
    triangleCount += segment.size;
  // Chain source IDs in flat storage. Hash collisions still require an
  // exact cyclic vertex comparison. Packed meshes may have gaps in id.
  constexpr auto none=std::numeric_limits<uint32_t>::max();
  std::vector<uint32_t> heads(2*triangleCount,none),previous(triangleSegments.size());
  for(size_t s=0;s<segments.size();++s) {
    const auto& segment = segments[s];
    for(size_t t=0;t<segment.size;++t) {
      const auto triangle = uint32_t(segment.off/3+t);
      triangleSegments[triangle] = uint32_t(s);
      const auto hash = triangleHash(vert,id,triangle);
      auto& head=heads[(hash^(hash>>32))%heads.size()];
      auto original=head;
      while(original!=none && !cyclicDuplicate(vert,id,triangle,original))
        original=previous[original];
      if(original==none) {
        previous[triangle]=head;
        head=triangle;
        continue;
        }
      auto [group,inserted] = duplicateGroup.emplace(original,uint32_t(rayDuplicates.size()));
      if(inserted)
        rayDuplicates.push_back({original});
      rayDuplicates[group->second].push_back(triangle);
      duplicateGroup.emplace(triangle,group->second);
      }
    }
  triangleDataReady = true;
  }

void PhysicVbo::adopt(std::vector<uint32_t>&& indices, std::vector<Segment>&& parts,
                      std::vector<std::vector<uint32_t>>&& duplicates) {
  id = std::move(indices);
  segments = std::move(parts);
  meshShape = nullptr;
  splitMeshShape = nullptr;
  // What prepareTriangleData derives: each triangle's segment, and every member of a group pointing at it.
  triangleSegments.assign(id.size()/3,std::numeric_limits<uint32_t>::max());
  for(size_t s=0;s<segments.size();++s)
    std::fill_n(triangleSegments.begin()+std::ptrdiff_t(segments[s].off/3),segments[s].size,uint32_t(s));
  rayDuplicates = std::move(duplicates);
  duplicateGroup.clear();
  for(size_t g=0;g<rayDuplicates.size();++g)
    for(const auto triangle:rayDuplicates[g])
      duplicateGroup.emplace(triangle,uint32_t(g));
  triangleDataReady = true;
  }

asset::MaterialGroup PhysicVbo::materialId(size_t triangle) const {
  prepareTriangleData();
  if(triangle<triangleSegments.size() && triangleSegments[triangle]<segments.size())
    return segments[triangleSegments[triangle]].mat;
  return asset::MaterialGroup::UNDEFINED;
  }

const char* PhysicVbo::sectorName(size_t triangle) const {
  prepareTriangleData();
  if(triangle<triangleSegments.size() && triangleSegments[triangle]<segments.size())
    return segments[triangleSegments[triangle]].sector;
  return nullptr;
  }

bool PhysicVbo::triangleVertices(uint32_t triangle, JPH::Vec3 (&vertices)[3]) const {
  prepareTriangleData();
  if(triangle>=triangleSegments.size() || triangleSegments[triangle]>=segments.size())
    return false;
  const auto* index = id.data()+3*size_t(triangle);
  for(size_t i=0;i<3;++i)
    if(index[i]>=vert.size())
      return false;
  for(size_t i=0;i<3;++i)
    vertices[i] = vert[index[i]];
  return true;
  }

float PhysicVbo::rayTriangleFraction(uint32_t triangle, JPH::Vec3Arg from, JPH::Vec3Arg to, bool backfaces) const {
  JPH::Vec3 vertices[3];
  if(!triangleVertices(triangle,vertices))
    return 1.f;
  // Refine the hit with Jolt's mesh intersection on the unquantized source face.
  const auto direction = to-from;
  if(!backfaces && (vertices[2]-vertices[0]).Cross(vertices[1]-vertices[0]).Dot(direction)<0.f)
    return 1.f;
  const float fraction = JPH::RayTriangle(from,direction,vertices[0],vertices[1],vertices[2],rayEdgeTolerance);
  return fraction<1.f ? fraction : 1.f;
  }

bool PhysicVbo::rayTriangleNormal(uint32_t triangle, JPH::Vec3& normal) const {
  JPH::Vec3 vertices[3];
  if(!triangleVertices(triangle,vertices))
    return false;
  for(const auto& vertex:vertices)
    for(JPH::uint axis=0;axis<3;++axis)
      if(!std::isfinite(vertex[axis]))
        return false;

  const auto cross = (vertices[1]-vertices[0]).CrossPrecise(vertices[2]-vertices[0]);
  const float lengthSq = cross.LengthSq();
  if(!std::isfinite(lengthSq) || lengthSq<=0.f)
    return false;
  const auto unit = cross.Normalized();
  for(JPH::uint axis=0;axis<3;++axis)
    if(!std::isfinite(unit[axis]))
      return false;
  normal = unit;
  return true;
  }

bool PhysicVbo::isRayEdge(uint32_t triangle, JPH::Vec3Arg point, float tolerance) const {
  JPH::Vec3 vertices[3];
  if(!triangleVertices(triangle,vertices))
    return false;
  double edge0[3], edge1[3], relative[3];
  for(JPH::uint axis=0;axis<3;++axis) {
    edge0[axis] = double(vertices[1][axis])-double(vertices[0][axis]);
    edge1[axis] = double(vertices[2][axis])-double(vertices[0][axis]);
    relative[axis] = double(point[axis])-double(vertices[0][axis]);
    }
  auto dot = [](const double (&a)[3], const double (&b)[3]) {
    return (a[0]*b[0]+a[1]*b[1])+a[2]*b[2];
    };
  const double normal[3] = {edge0[1]*edge1[2]-edge0[2]*edge1[1],
                            edge0[2]*edge1[0]-edge0[0]*edge1[2],
                            edge0[0]*edge1[1]-edge0[1]*edge1[0]};
  // The squared cross product avoids cancellation in the Gram determinant
  // for very thin triangles. Dot products project the point onto the plane.
  const double determinant = dot(normal,normal);
  if(!std::isfinite(determinant) || determinant<=0.)
    return false;
  const double area0[3] = {relative[1]*edge1[2]-relative[2]*edge1[1],
                           relative[2]*edge1[0]-relative[0]*edge1[2],
                           relative[0]*edge1[1]-relative[1]*edge1[0]};
  const double area1[3] = {edge0[1]*relative[2]-edge0[2]*relative[1],
                           edge0[2]*relative[0]-edge0[0]*relative[2],
                           edge0[0]*relative[1]-edge0[1]*relative[0]};
  const double u = dot(area0,normal)/determinant;
  const double v = dot(area1,normal)/determinant;
  const double w = 1.-u-v;
  if(!std::isfinite(u) || !std::isfinite(v) || !std::isfinite(w))
    return false;
  // The input is already bounded to the native compressed face. A point just
  // outside its original face is also an edge ambiguity caused by compression.
  return std::min({u,v,w})<=double(tolerance);
  }

bool PhysicVbo::hasRayDuplicates(uint32_t triangle) const {
  prepareTriangleData();
  return duplicateGroup.find(triangle)!=duplicateGroup.end();
  }

uint32_t PhysicVbo::resolveRayTriangle(uint32_t triangle) const {
  prepareTriangleData();
  const auto group = duplicateGroup.find(triangle);
  // Identical faces with the same winding share one material and sector for
  // ray hits. Source segment order is stable across Jolt BVH rebuilds.
  return group==duplicateGroup.end() ? triangle : rayDuplicates[group->second].front();
  }

bool PhysicVbo::isEmpty() const {
  return segments.empty();
  }

JPH::ShapeRefC PhysicVbo::shape(bool splitLargeTriangles) const {
  SplitBuffers buffers;
  return buildShape(splitLargeTriangles,buffers);
  }

JPH::ShapeRefC PhysicVbo::shape(SplitBuffers& buffers) const {
  return buildShape(true,buffers);
  }

JPH::ShapeRefC PhysicVbo::buildShape(bool splitLargeTriangles, SplitBuffers& buffers) const {
  auto& cached=splitLargeTriangles ? splitMeshShape : meshShape;
  if(cached!=nullptr || isEmpty())
    return cached;

  LoadProbe::Vobs::Scope probe("mesh_shape_cook");
  Physics::initialize();
  prepareTriangleData();

  size_t triangleCount = 0;
  for(auto& segment:segments)
    triangleCount += segment.size;

  auto& triangles=buffers.triangles;
  if(triangleCount>std::numeric_limits<uint32_t>::max())
    throw std::length_error("collision mesh triangle order exceeds 32 bits");
  triangles.clear();
  triangles.reserve(triangleCount);
  bool hasLongTriangles=false;
  for(size_t s=0;s<segments.size();++s) {
    auto& segment = segments[s];
    for(size_t t=0;t<segment.size;++t) {
      const size_t off = segment.off + 3*t;
      // Retain the source triangle ID across Jolt's tree reordering. The ID
      // resolves to its material and sector and to any exact cyclic copies.
      triangles.push_back({{id[off],id[off+1],id[off+2]},uint32_t(off/3),uint32_t(triangles.size())});
      hasLongTriangles=hasLongTriangles || longestEdgeSquared(vert,triangles.back().triangle)>maxTriangleEdge*maxTriangleEdge;
      }
    }

  const auto* vertices=&vert;
  if(splitLargeTriangles && hasLongTriangles) {
    // Subdivide only the native mesh. Source vertices, planes, material and
    // sector IDs remain exact for gameplay rays.
    buffers.vertices.assign(vert.begin(),vert.end());
    splitTriangles(buffers);
    vertices=&buffers.vertices;
    }

  MeshScratch scratch;
  if(meshBounds(*vertices,triangles,0,triangles.size()).GetSize().LengthSq()<=maxMeshDiagonal*maxMeshDiagonal) {
    cached=createMesh(*vertices,triangles,0,triangles.size(),JPH::Vec3::sZero(),scratch);
    }
  else {
    JPH::StaticCompoundShapeSettings compound;
    addMeshChunks(*vertices,triangles,0,triangles.size(),compound,splitLargeTriangles ? 2u : 0u,scratch);
    if(compound.mSubShapes.empty())
      return nullptr;
    const auto result=compound.Create();
    if(result.HasError())
      throw std::runtime_error("Unable to build compound physics mesh: " + std::string(result.GetError().c_str()));
    cached=result.Get();
    }
  if(!hasLongTriangles)
    meshShape=splitMeshShape=cached;
  return cached;
  }

std::string_view PhysicVbo::validateSectorName(std::string_view name) const {
  if(name.empty())
    return "";
  for(auto& i:segments)
    if(i.sector!=nullptr && name==i.sector)
      return i.sector;
  return "";
  }
