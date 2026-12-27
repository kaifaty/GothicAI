#pragma once

#include <vector>
#include <cstdint>
#include <unordered_map>
#include <Tempest/Matrix4x4>

#include "asset/material.h"

#include "physics/physics.h"
#include "resourcetypes.h"
#include <Jolt/Core/UnorderedMap.h>
#include <Jolt/Geometry/IndexedTriangle.h>

class PackedMesh;

class PhysicVbo final {
  public:
    using Vertex = ResourceTypes::Vertex;

    struct SplitBuffers {
      struct Triangle {
        // Jolt's material index is always zero. Add it only in the child mesh.
        JPH::IndexedTriangleNoMaterial triangle;
        uint32_t sourceId;
        uint32_t order;
        };
      static_assert(sizeof(Triangle)==5*sizeof(uint32_t));
      std::vector<Triangle> triangles;
      std::vector<JPH::Vec3> vertices;
      JPH::UnorderedMap<uint64_t,uint32_t> vertexMap;
      };

    PhysicVbo(PackedMesh&& packed);
    PhysicVbo(const PackedMesh& packed, std::vector<uint32_t>&& indices);
    PhysicVbo(const std::vector<JPH::Vec3>* v);

    PhysicVbo(const PhysicVbo&)=delete;
    PhysicVbo(PhysicVbo&&)=delete;

    void reserveTriangles(size_t count,size_t runs) { id.reserve(3*count); segments.reserve(runs); }
    // Drop all triangle and shape state before refilling a retired terrain mesh.
    void clearTriangles();

    void                    addIndex(const std::vector<uint32_t>& index, size_t iboOff, size_t iboLen, asset::MaterialGroup material);
    void                    addIndex(const std::vector<uint32_t>& index, size_t iboOff, size_t iboLen, asset::MaterialGroup material, const char* sector);
    asset::MaterialGroup   materialId(size_t triangle) const;
    auto                    sectorName(size_t triangle) const -> const char*;
    bool                    triangleVertices(uint32_t triangle, JPH::Vec3 (&vertices)[3]) const;
    // Use the same barycentric allowance at compressed mesh seams and on source faces.
    static constexpr float rayEdgeTolerance = 1.e-4f;
    float                   rayTriangleFraction(uint32_t triangle, JPH::Vec3Arg from, JPH::Vec3Arg to,
                                               bool backfaces=false) const;
    bool                    rayTriangleNormal(uint32_t triangle, JPH::Vec3& normal) const;
    bool                    isRayEdge(uint32_t triangle, JPH::Vec3Arg point, float tolerance) const;
    bool                    hasRayDuplicates(uint32_t triangle) const;
    uint32_t                resolveRayTriangle(uint32_t triangle) const;
    bool                    isEmpty() const;
    JPH::ShapeRefC          shape(bool splitLargeTriangles = false) const;
    JPH::ShapeRefC          shape(SplitBuffers& buffers) const;
    // Exact source geometry, before Jolt's triangle BVH quantization.
    void                    appendVertices(std::vector<JPH::Vec3>& points, const Tempest::Matrix4x4& transform) const;
    size_t                  vertexCount() const { return vert.size(); }
    size_t                  triangleCount() const { return id.size()/3; }

    std::string_view        validateSectorName(std::string_view name) const;

    struct Segment {
      size_t                off;
      size_t                size;
      asset::MaterialGroup mat;
      const char*           sector=nullptr;
      };

  private:
    friend class DynamicWorld;
    friend class TerrainQueries;
    friend class CollisionCache;
    friend class StaticCollision;
    friend struct BaseContentContract;
    friend struct AssetDigest;
    PhysicVbo(const std::vector<Vertex>& v);

    JPH::ShapeRefC buildShape(bool splitLargeTriangles, SplitBuffers& buffers) const;
    void addSegment(size_t indexSize,size_t offset, asset::MaterialGroup material, const char* sector);
    void invalidateTriangles();
    void prepareTriangleData() const;
    // The collision cache's data (collisioncache.h): the index list and segments as addIndex left them and the ray
    // duplicate groups prepareTriangleData found; the rest of the triangle data follows from them.
    void adopt(std::vector<uint32_t>&& indices, std::vector<Segment>&& segments,
               std::vector<std::vector<uint32_t>>&& duplicates);

    std::vector<JPH::Vec3>        vStorage;
    const std::vector<JPH::Vec3>&  vert;
    std::vector<uint32_t>         id;
    std::vector<Segment>          segments;
    mutable bool                 triangleDataReady=false;
    mutable std::vector<uint32_t> triangleSegments;
    mutable std::unordered_map<uint32_t,uint32_t> duplicateGroup;
    mutable std::vector<std::vector<uint32_t>> rayDuplicates;
    mutable JPH::ShapeRefC        meshShape;
    mutable JPH::ShapeRefC        splitMeshShape;
  };
