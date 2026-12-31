#pragma once

#include <Tempest/Device>
#include <Tempest/Matrix4x4>
#include <Tempest/UniformBuffer>

#include <span>

#include "graphics/visualobjects.h"
#include "graphics/landscapeseamfield.h"
#include "graphics/mesh/submesh/staticmesh.h"

class PackedMesh;
struct ChunkId;

class Landscape final {
  public:
    Landscape(VisualObjects& visual, const PackedMesh& wmesh, LandscapeSeamField* seams = nullptr);
    Landscape(VisualObjects& visual, const PackedMesh& wmesh, LandscapePages& pages, const Tempest::Vec3& texturePosition,
              LandscapeSeamField* seams = nullptr, const ChunkId* chunkId = nullptr,
              const LandscapeSeamField::RawChunk* rawSeams = nullptr, bool immediateSeamCommit = true,
              std::span<const Material> materials = {});
    ~Landscape();

    void setVisible(bool visible);
    size_t levelRecordCount() const { return levelRecords; }

  private:
    void init(const PackedMesh& packed, bool wholeWorld, const Tempest::Vec3* texturePosition = nullptr,
              LandscapeSeamField* seams = nullptr, const ChunkId* chunkId = nullptr,
              const LandscapeSeamField::RawChunk* rawSeams = nullptr, bool immediateSeamCommit = true,
              std::span<const Material> materials = {});
    using Item = VisualObjects::Item;

    // The ray scene: the solid (0) and the alpha-tested (1) submeshes as a BLAS each, a geometry per submesh, built
    // with the Landscape (a chunk: at its publication) and recycled with it; water keeps a BLAS of its submesh
    struct RtPart {
      Tempest::AccelerationStructure blas;
      size_t                         id = size_t(-1);  // VisualObjects::addRtLandscape
      };

    VisualObjects&         visual;
    StaticMesh             mesh;
    Tempest::StorageBuffer meshletDesc;
    std::vector<Item>      blocks;
    size_t                 levelRecords = 0;
    RtPart                 rt[2];
  };
