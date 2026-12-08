#pragma once

#include "clusterlod.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace ClusterVoxels { struct VoxelCluster; }

namespace ClusterPages {

constexpr uint32_t PageSizeBytes  = 65536u;
constexpr uint32_t PageSizeWords  = PageSizeBytes / 4u;
constexpr uint32_t PageAlignBytes = 16u;
constexpr uint32_t BvhArity       = 4u;
constexpr uint32_t InvalidIndex   = 0xFFFFFFFFu;
constexpr uint32_t BvhLeafBit     = 0x80000000u;
constexpr uint32_t PageFlagRoot            = 1u;
constexpr uint32_t PageFlagSmoothNormals   = 2u;
constexpr uint32_t PageFlagTreeSkin        = 4u;
constexpr uint32_t PageFlagVoxels          = 8u;
constexpr uint32_t ClusterFlagGreyRgb      = 1u;
constexpr uint32_t ClusterFlagSmoothNormal = 2u;
constexpr uint32_t ClusterFlagTreeSkin     = 4u;
constexpr uint32_t ClusterFlagVoxel        = 8u;
constexpr uint32_t MaxLeafClusters         = 8u;
constexpr uint32_t MaxTreeBones            = 4096u; // 12-bit bone indices in ClusterFlagTreeSkin

// GPU-aligned tree wind rig bone (32 bytes, std430-ready; mirrors TreeNanite::Bone & tree_pose.comp).
// kind: 0 = Root, 1 = Trunk, 2 = Whorl, 3 = Shoot.
struct TreeBone {
  ClusterLod::Point pivot  = {0.f, 0.f, 0.f};
  uint32_t          parent = InvalidIndex;
  ClusterLod::Point axis   = {0.f, 1.f, 0.f};
  uint32_t          kind   = 0u;
  };

static_assert(sizeof(TreeBone) == 32);

// Upper rotation angles in radians per bone kind (matches tree_nanite_pose.comp / tree_pose.comp).
constexpr std::array<float, 4> TreeWindAngleLimit = {0.f, 0.022f, 0.025f, 0.10f};

// Exact binary power-of-two quantization grid steps (centimetres).
// Using an identical power-of-two grid across adjacent world chunks guarantees
// bit-identical quantized positions on shared vertices (zero cracks).
constexpr float DefaultWorldPositionStep  = 1.0f / 8.0f;   // max error <= 0.625 mm
constexpr float MinObjectPositionStep     = 1.0f / 64.0f;  // max error <= 0.078 mm
constexpr float MinUvStep                 = 1.0f / 1024.0f; // max error <= 0.5 texel on 1K texture

// GPU-aligned 4-way BVH child slot (48 bytes, std430-ready).
// Internal child: flagsAndCount == 1 (valid) or 0 (empty), childIndex == node index.
// Leaf child:     (flagsAndCount & BvhLeafBit) != 0,
//                 clusterCount = flagsAndCount & 0xFFFFu,
//                 pageId       = childIndex >> 10u,
//                 clusterStart = childIndex & 0x3FFu.
struct BvhChild {
  ClusterLod::Sphere bounds {};
  ClusterLod::Sphere lodBounds {};
  float              minOwnErrorCm    = 0.f;
  float              maxParentErrorCm = 0.f;
  uint32_t           childIndex       = InvalidIndex;
  uint32_t           flagsAndCount    = 0;

  bool isValid() const { return flagsAndCount != 0u; }
  bool isLeaf()  const { return (flagsAndCount & BvhLeafBit) != 0u; }
  uint32_t leafPageId()       const { return childIndex >> 10u; }
  uint32_t leafClusterStart() const { return childIndex & 0x3FFu; }
  uint32_t leafClusterCount() const { return flagsAndCount & 0xFFFFu; }
  };

struct BvhNode {
  BvhChild children[BvhArity];
  };

static_assert(sizeof(BvhChild) == 48);
static_assert(sizeof(BvhNode) == 192);

// Disk/CPU metadata for one compressed cluster page (48 bytes).
struct PageHeader {
  ClusterLod::Sphere bounds {};
  uint64_t           blobOffset   = 0;
  uint32_t           byteSize     = 0; // <= PageSizeBytes, 16-byte aligned
  uint32_t           clusterCount = 0;
  uint32_t           depOffset    = 0; // slice into Asset::pageDeps
  uint32_t           depCount     = 0;
  uint32_t           flags        = 0; // PageFlagRoot
  uint32_t           maxLevel     = 0;

  bool isRoot() const { return (flags & PageFlagRoot) != 0u; }
  };

static_assert(sizeof(PageHeader) == 48);

// In-page GPU header at word offset 0 of each compressed page (32 bytes).
struct InPageHeader {
  uint32_t clusterCount           = 0;
  uint32_t groupCount             = 0;
  uint32_t groupTableWordOffset   = 0;
  uint32_t clusterTableWordOffset = 0;
  float    positionStep           = 0.f;
  uint32_t pageId                 = 0;
  uint32_t flags                  = 0;
  uint32_t clusterIdsWordOffset   = 0;
  };

static_assert(sizeof(InPageHeader) == 32);

// Deduplicated LOD group entry inside a page (24 bytes).
struct InPageGroup {
  ClusterLod::Sphere bounds {};
  float              errorCm          = 0.f;
  uint32_t           globalGroupIndex = 0;
  };

static_assert(sizeof(InPageGroup) == 24);

// Per-cluster descriptor inside a page (64 bytes, 1 cache line, std430-ready).
struct InPageCluster {
  ClusterLod::Sphere bounds {};
  int32_t            qOrigin[3]        = {0, 0, 0};
  uint32_t           materialAndCounts = 0; // material:16 | vertexCount:8 | triangleCount:8
  uint32_t           groupRefs         = 0; // localRefinedGroup:16 (0xFFFF=NoGroup) | localParentGroup:16
  uint32_t           bitCounts         = 0; // posX:5 | posY:5 | posZ:5 | uvU:5 | uvV:5 | level:7
  uint32_t           colorBitsAndStride = 0; // r:4 | g:4 | b:4 | a:4 | vertexBitStride:8 | idxDeltaBits:4 | flags:4
  uint32_t           baseColor         = 0;
  int32_t            qUvOrigin[2]      = {0, 0};
  float              uvStep            = 0.f;
  uint32_t           dataOffsets       = 0; // vertexWordOffset:16 | indexWordOffset:16

  uint32_t material()      const { return materialAndCounts & 0xFFFFu; }
  uint32_t vertexCount()   const { return (materialAndCounts >> 16u) & 0xFFu; }
  uint32_t triangleCount() const { return (materialAndCounts >> 24u) & 0xFFu; }
  uint32_t localRefined()  const { return groupRefs & 0xFFFFu; }
  uint32_t localParent()   const { return (groupRefs >> 16u) & 0xFFFFu; }
  uint32_t posBitsX()      const { return bitCounts & 0x1Fu; }
  uint32_t posBitsY()      const { return (bitCounts >> 5u) & 0x1Fu; }
  uint32_t posBitsZ()      const { return (bitCounts >> 10u) & 0x1Fu; }
  uint32_t uvBitsU()       const { return (bitCounts >> 15u) & 0x1Fu; }
  uint32_t uvBitsV()       const { return (bitCounts >> 20u) & 0x1Fu; }
  uint32_t level()         const { return (bitCounts >> 25u) & 0x7Fu; }
  uint32_t colorBitsR()    const { return colorBitsAndStride & 0xFu; }
  uint32_t colorBitsG()    const { return (colorBitsAndStride >> 4u) & 0xFu; }
  uint32_t colorBitsB()    const { return (colorBitsAndStride >> 8u) & 0xFu; }
  uint32_t colorBitsA()    const { return (colorBitsAndStride >> 12u) & 0xFu; }
  uint32_t vertexBitStride() const { return (colorBitsAndStride >> 16u) & 0xFFu; }
  uint32_t indexDeltaBits()  const { return (colorBitsAndStride >> 24u) & 0xFu; }
  uint32_t clusterFlags()    const { return (colorBitsAndStride >> 28u) & 0xFu; }
  uint32_t vertexWordOffset() const { return dataOffsets & 0xFFFFu; }
  uint32_t indexWordOffset()  const { return (dataOffsets >> 16u) & 0xFFFFu; }
  };

static_assert(sizeof(InPageCluster) == 64);

struct BuildOptions {
  float minPositionStep   = MinObjectPositionStep;
  float minUvStep         = MinUvStep;
  bool  fixedPositionStep = false; // true for world chunks so adjacent chunks share an identical global grid
  // Optional per-material max |displacement| in cm (indexed by Cluster::material) to conservatively
  // inflate cluster, page, and BVH visibility bounds offline.
  std::span<const float>             materialMaxDisplacementCm = {};
  // Optional per-vertex smooth positional displacement normals (parallel to graph.vertices, e.g.
  // stitched across 64 m world chunk boundaries). Empty => computed deterministically from graph.
  std::span<const ClusterLod::Point> smoothNormals             = {};
  // Optional per-vertex tree wind skinning (parallel to graph.vertices; defaults to graph.skin when empty).
  std::span<const ClusterLod::Skin>  vertexSkin                = {};
  // Optional per-vertex conservative wind travel in cm (parallel to graph.vertices) to inflate visibility bounds.
  std::span<const float>             vertexWindPadCm           = {};
  // Optional per-material conservative wind travel in cm (indexed by Cluster::material).
  std::span<const float>             materialWindPadCm         = {};
  // Optional bone rig stored on the resulting Asset (for .clod v4/v5 skinned wind trees).
  std::span<const TreeBone>          rigBones                  = {};
  float                              rigHeightCm               = 0.f;
  float                              rigMaxWindTravelCm        = 0.f;
  // Optional Nanite Voxel clusters appended after triangle clusters (for .clod v5 trees).
  std::span<const ClusterVoxels::VoxelCluster> voxelClusters = {};
  };

// Self-contained paged cluster hierarchy + 4-way BVH for one mesh or world chunk.
struct Asset {
  float                          positionStep       = DefaultWorldPositionStep;
  uint32_t                       rootPageCount      = 0;
  uint32_t                       clusterCount       = 0;
  std::vector<ClusterLod::Group> groups;            // parallel to source Graph::groups
  std::vector<uint32_t>          groupChildPage;    // page holding clusters whose parentGroup == g (or InvalidIndex)
  std::vector<BvhNode>           bvhNodes;
  std::vector<PageHeader>        pages;
  std::vector<uint32_t>          pageDeps;          // flattened dependency lists indexed by PageHeader::{depOffset,depCount}
  std::vector<uint8_t>           pageBlob;          // concatenated 16-byte-aligned compressed pages
  std::vector<TreeBone>          rigBones;          // optional tree wind rig (empty for non-rigged meshes)
  float                          rigHeightCm        = 0.f;
  float                          rigMaxWindTravelCm = 0.f;

  bool empty() const { return pages.empty(); }
  bool hasTreeRig() const { return !rigBones.empty(); }
  bool hasVoxels() const {
    for(const auto& p : pages)
      if((p.flags & PageFlagVoxels) != 0u)
        return true;
    return false;
    }
  size_t pageByteSize() const { return pageBlob.size(); }
  size_t totalByteSize() const {
    return groups.size() * sizeof(ClusterLod::Group) +
           groupChildPage.size() * sizeof(uint32_t) +
           bvhNodes.size() * sizeof(BvhNode) +
           pages.size() * sizeof(PageHeader) +
           pageDeps.size() * sizeof(uint32_t) +
           rigBones.size() * sizeof(TreeBone) +
           pageBlob.size();
    }
  };

// Quantize a single coordinate to the deterministic global power-of-two lattice.
int32_t quantizeCoord(float value, float step);
float   dequantizeCoord(int32_t q, float step);

// Octahedral 8x2-bit normal encoding/decoding (16 bits packed in low bits).
uint32_t encodeOctNormal8x2(const ClusterLod::Point& n);
ClusterLod::Point decodeOctNormal8x2(uint32_t packed);

// Compute deterministic angle-weighted smooth positional displacement normals (parallel to graph.vertices)
// keyed by quantized lattice coordinates on positionStep so shared vertices across hard edges, UV seams,
// material seams, clusters, and mixed LOD cuts receive bit-identical displacement directions.
std::vector<ClusterLod::Point> computeSmoothNormals(const ClusterLod::Graph& graph, float positionStep);

// Shared deterministic angle-weighted smooth normal accumulator (also used by worldchunkcook.cpp
// so adjacent 64 m .wcb chunks share bit-identical smooth normals across chunk borders).
class SmoothNormalAccumulator {
  public:
    explicit SmoothNormalAccumulator(float positionStep = DefaultWorldPositionStep);
    ~SmoothNormalAccumulator();
    SmoothNormalAccumulator(SmoothNormalAccumulator&&) noexcept;
    SmoothNormalAccumulator& operator=(SmoothNormalAccumulator&&) noexcept;

    void addTriangle(const ClusterLod::Point& p0, const ClusterLod::Point& p1, const ClusterLod::Point& p2,
                     const ClusterLod::Point& n0, const ClusterLod::Point& n1, const ClusterLod::Point& n2,
                     bool isL0 = true);
    ClusterLod::Point resolve(const ClusterLod::Point& position, const ClusterLod::Point& fallbackNormal) const;

  private:
    struct Impl;
    float posStep = DefaultWorldPositionStep;
    Impl* impl    = nullptr;
  };

// Build compressed 64 KB pages (Root + Streaming) and a 4-way BVH from a ClusterLod::Graph.
Asset build(const ClusterLod::Graph& graph, const BuildOptions& options = {});

// Validate structural integrity of a built or deserialized Asset.
bool validate(const Asset& asset);
// Validate BVH bounds/leaf indices and reject cycles (used by validate() and streaming metadata readers).
bool validateBvh(std::span<const BvhNode> bvhNodes, std::span<const PageHeader> pages);
// Validate one compressed page buffer in isolation (used by async streaming disk workers).
bool validatePageBytes(std::span<const uint8_t> pageBytes, uint32_t expectedPageId,
                       uint32_t expectedClusterCount, float expectedPositionStep,
                       uint32_t groupCount, uint32_t totalClusterCount);

// Validate a tree wind bone rig (topological parent < index, unit-nonzero axes, <= MaxTreeBones).
bool validateTreeRig(std::span<const TreeBone> bones);

// Conservative upper bound on a skinned vertex's wind travel in cm (matches TreeNanite::windTravel).
float computeTreeWindTravel(std::span<const TreeBone> bones,
                            const ClusterLod::Point& pos,
                            const ClusterLod::Skin& skin);

// Decode one cluster from raw page bytes into vertices (<= 64) and local triangle indices (<= 192).
struct DecodedCluster {
  ClusterLod::Cluster             meta {};
  std::vector<ClusterLod::Vertex> vertices;
  std::vector<ClusterLod::Point>  smoothNormals; // displacement normals (parallel to vertices; == shading normal if unsplit)
  std::vector<ClusterLod::Skin>   skin;          // populated when ClusterFlagTreeSkin is set
  std::vector<uint8_t>            indices;
  uint32_t                        globalClusterIndex = 0;
  bool                            isVoxel            = false;
  };

bool decodeCluster(std::span<const uint8_t> pageBytes, uint32_t localClusterIndex, DecodedCluster& out);

// Reconstruct a full ClusterLod::Graph from all pages (for legacy fallback & verification).
ClusterLod::Graph decodeToGraph(const Asset& asset);

// Reference uncompressed GPU geometry size (PackedMesh VBO + IBO + cluster metadata) for compression metrics.
size_t uncompressedGpuBytes(const ClusterLod::Graph& graph);

// Deterministic BVH traversal selecting global cluster indices for a view and error threshold.
// If residentPages is non-empty (size == asset.pages.size()), enforces prefix-resident fallback
// (0 holes, 0 double-draws, 0 cracks) and writes missing page IDs into requestedPages if provided.
struct BvhCutStats {
  uint32_t nodesVisited    = 0;
  uint32_t nodesPruned     = 0;
  uint32_t clustersTested  = 0;
  uint32_t clustersEmitted = 0;
  };

std::vector<uint32_t> selectCutBvh(const Asset& asset, const ClusterLod::View& view, float thresholdPx,
                                   std::span<const uint8_t> residentPages = {},
                                   std::vector<uint32_t>* requestedPages = nullptr,
                                   BvhCutStats* stats = nullptr);

// 64-bit deterministic FNV-1a digest of an Asset's binary payload (for ARM64 == x86-64 determinism checks).
uint64_t digest64(const Asset& asset);

}
