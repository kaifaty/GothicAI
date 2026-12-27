#pragma once

#include <Tempest/StorageBuffer>
#include <Tempest/Vec>
#include <atomic>
#include <cstdint>
#include <span>

#include "resourcetypes.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/drawbuckets.h"
#include "graphics/rangeallocator.h"

class DrawClusters {
  public:
    DrawClusters();
    ~DrawClusters();

    using Bucket = DrawBuckets::Bucket;
    static constexpr uint32_t HistoryStatic = 0x80000000u;
    // The lower half of shadowCommandId keeps the shadow command. Bits 16-18 are diagnostic.
    static constexpr uint32_t ShadowVisual = 1u << 16;
    static constexpr uint32_t ShadowCoarse = 2u << 16;
    static constexpr uint32_t ShadowProbeChanged = 1u << 18;
    static constexpr uint32_t ShadowSunLod = 1u << 19; // instance has an active solar caster
    static constexpr uint32_t ShadowMidSunShift = 20; // two bits of TreeLevelBand::MidSun

    struct alignas(16) Cluster final {
      Tempest::Vec3 pos;
      float         r            = 0;
      uint32_t      bucketId     = 0;
      uint32_t      commandId    = 0;
      uint32_t      firstMeshlet = 0;
      uint32_t      meshletCount = 0;
      uint32_t      instanceId   = 0;
      uint32_t      pad[3]       = {};
      };
    static_assert(sizeof(Cluster)==48);

    struct alignas(16) ShadowCluster final {
      uint32_t firstMeshlet = 0;
      uint32_t meshletCount = 0; // zero keeps the visual range and command
      uint32_t commandId    = 0;
      uint32_t padding      = 0;

      bool empty() const { return firstMeshlet==0 && meshletCount==0 && commandId==0; }
      bool operator==(const ShadowCluster& other) const = default;
      };
    static_assert(sizeof(ShadowCluster)==16);

    Cluster& operator[](size_t i) { return clusters[i]; }
    const Cluster& operator[](size_t i) const { return clusters[i]; }
    size_t   size() const { return clusters.size(); }
    void     markClusters(size_t id, size_t count = 1);

    ShadowCluster shadow(size_t id) const;
    void          setShadow(size_t id, const ShadowCluster& sc);

    uint32_t history(size_t id) const { return id<historyGenerations.size() ? historyGenerations[id] : 0u; }
    void     setHistoryStatic(size_t id);
    void     bumpHistory(size_t id);

    uint32_t alloc(const PackedMesh::Cluster* cluster, size_t firstMeshlet, size_t meshletCount, uint32_t bucketId,
                   uint16_t commandId, std::span<const PackedMesh::ClusterLevel> levels, uint32_t instanceId);
    uint32_t alloc(const Bucket&  bucket,  size_t firstMeshlet, size_t meshletCount, uint32_t bucketId, uint16_t commandId);
    void     free(uint32_t id, uint32_t numCluster);

    bool     commit(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);

    auto     ssbo() -> Tempest::StorageBuffer& { return clustersGpu; }
    auto     ssbo() const -> const Tempest::StorageBuffer& { return clustersGpu; }
    bool     hasLevels() const { return !levels.empty(); }
    const Tempest::StorageBuffer& levelIndicesSsbo() const { return hasLevels() ? levelIndicesGpu : noLevelsGpu; }
    const Tempest::StorageBuffer& levelsSsbo() const { return hasLevels() ? levelsGpu : noLevelsGpu; }
    size_t   levelBufferBytes() const { return levelIndicesGpu.byteSize() + levelsGpu.byteSize(); }
    bool     hasShadows() const { return !shadows.empty(); }
    const Tempest::StorageBuffer& shadowIndicesSsbo() const { return hasShadows() ? shadowIndicesGpu : noShadowsGpu; }
    const Tempest::StorageBuffer& shadowsSsbo() const { return hasShadows() ? shadowsGpu : noShadowsGpu; }
    const Tempest::StorageBuffer& historySsbo() const { return !historyGpu.isEmpty() ? historyGpu : noShadowsGpu; }

  private:
    struct Range {
      size_t begin = 0;
      size_t end   = 0;
      };

    struct ScratchPatch {
      std::vector<uint32_t> header;
      std::vector<Cluster>  patch;
      };

    struct Patch {
      Tempest::StorageBuffer indices;
      Tempest::StorageBuffer data;
      };

    void                           patchClusters(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);
    void                           commitSideTables(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);
    template<class T>
    void                           uploadRange(Tempest::Encoder<Tempest::CommandBuffer>& cmd, Tempest::StorageBuffer& dst,
                                               const std::vector<T>& src, Range& dirty, Tempest::StorageBuffer& staging);
    void                           markHistoryDirty(size_t id);
    void                           uploadHistory(Tempest::Encoder<Tempest::CommandBuffer>& cmd, Tempest::StorageBuffer& staging);
    void                           allocLevels(size_t first, std::span<const PackedMesh::ClusterLevel> source);
    void                           freeLevels(uint32_t first, uint32_t count);
    void                           freeShadows(uint32_t first, uint32_t count);
    size_t                         implAlloc(size_t count);

    std::vector<Cluster>           clusters;
    RangeAllocator                 ranges;
    Tempest::StorageBuffer         clustersGpu;
    std::vector<uint32_t>          clustersDurty;
    std::vector<uint64_t>          clustersDurtyL1;
    std::atomic<uint32_t>          dirtyMinWord     {UINT32_MAX};
    std::atomic<uint32_t>          dirtyMaxWord     {0};
    std::atomic_bool               clustersDurtyBit {false};

    // The zero index leaves the cluster on its original draw path. Record slots
    // can be recycled independently of the cluster allocator's contiguous ranges.
    std::vector<uint32_t>          levelIndices;
    std::vector<PackedMesh::ClusterLevel> levels;
    std::vector<uint32_t>          freeLevelsIds;
    Range                          dirtyLevelIndices {size_t(-1), 0};
    Range                          dirtyLevels {size_t(-1), 0};
    Tempest::StorageBuffer         levelIndicesGpu, levelsGpu, noLevelsGpu;

    // Indexed shadow overrides (firstMeshlet, meshletCount, commandId + flags) for
    // clusters whose shadow range or flags differ from their visual range.
    std::vector<uint32_t>          shadowIndices;
    std::vector<ShadowCluster>     shadows;
    std::vector<uint32_t>          freeShadowIds;
    Range                          dirtyShadowIndices {size_t(-1), 0};
    Range                          dirtyShadows {size_t(-1), 0};
    Tempest::StorageBuffer         shadowIndicesGpu, shadowsGpu, noShadowsGpu;

    // Per-cluster HiZ-history generation & HistoryStatic bit, bound only by the
    // three HiZ-history shaders so ordinary visibility/VSM passes stay 32 B/cluster.
    static constexpr size_t        SparseHistoryLimit = 512;
    std::vector<uint32_t>          historyGenerations;
    Range                          dirtyHistory {size_t(-1), 0};
    std::vector<uint32_t>          dirtyHistoryIds;
    bool                           dirtyHistoryOverflow = false;
    Tempest::StorageBuffer         historyGpu;

    std::vector<uint32_t>          sidePatchScratch;
    Tempest::StorageBuffer         sidePatch[ResourceTypes::MaxFramesInFlight][5];

    ScratchPatch                   scratch;

    Patch                          patch[ResourceTypes::MaxFramesInFlight];
  };
