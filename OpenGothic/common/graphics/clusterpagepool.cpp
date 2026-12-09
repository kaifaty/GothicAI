#include "clusterpagepool.h"
#include "mesh/clustervoxels.h"
#include "displacement.h"

#include <Tempest/Device>
#include <Tempest/Log>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string_view>

#include "graphics/drawcommands.h"
#include "graphics/encodebatch.h"
#include "graphics/globalsopt.h"
#include "graphics/shaders.h"
#include "graphics/visbuffer.h"
#include "graphics/vsmcache.h"
#include "resources.h"
#include "settings.h"

using namespace Tempest;

namespace {

bool parseBoolFlag(const char* value, bool& out) {
  if(value==nullptr || *value=='\0')
    return false;
  const std::string_view v(value);
  if(v=="1" || v=="true" || v=="on" || v=="yes") {
    out = true;
    return true;
    }
  if(v=="0" || v=="false" || v=="off" || v=="no") {
    out = false;
    return true;
    }
  return false;
  }

bool envOrIniEnabled(const char* env, const char* setting, bool defVal) {
  bool parsed = defVal;
  if(parseBoolFlag(std::getenv(env), parsed))
    return parsed;
  if(Settings::exists() && Settings::has("INTERNAL", setting))
    return Settings::getI("INTERNAL", setting) != 0;
  return defVal;
  }

void uploadBuffer(Encoder<CommandBuffer>& cmd, StorageBuffer& dst, const void* data, size_t byteSize) {
  if(byteSize==0)
    return;
  auto& device = Resources::device();
  const size_t words = byteSize / sizeof(uint32_t);
  const size_t maxCopyWords = std::max<size_t>(64u, size_t(device.properties().compute.maxGroups.x) * 64u);
  if(words > maxCopyWords) {
    Resources::recycle(std::move(dst));
    dst = device.ssbo(data, byteSize);
    return;
    }
  if(dst.byteSize()<byteSize || dst.byteSize()>=2*byteSize) {
    Resources::recycle(std::move(dst));
    dst = device.ssbo(Uninitialized, byteSize);
    }
  auto staging = device.ssbo(BufferHeap::Upload, data, byteSize);
  cmd.setBinding(0, dst);
  cmd.setBinding(1, staging);
  cmd.setPipeline(Shaders::inst().copyBuf);
  cmd.dispatchThreads(words);
  Resources::recycle(std::move(staging));
  }

} // namespace

ClusterPageAsset::~ClusterPageAsset() {
  if(assetId!=ClusterPages::InvalidIndex)
    ClusterPagePool::inst().unregisterAsset(assetId);
  }

bool ClusterPagePool::enabled() {
  if(!envOrIniEnabled("OPENGOTHIC_CLUSTER_LOD", "clusterLod", true))
    return false;
  if(!envOrIniEnabled("OPENGOTHIC_CLUSTER_LOD_MESHES", "clusterLodMeshes", true))
    return false;
  return envOrIniEnabled("OPENGOTHIC_CLUSTER_STREAMING", "clusterStreaming", true);
  }

bool ClusterPagePool::bvhEnabled() {
  return envOrIniEnabled("OPENGOTHIC_CLUSTER_BVH", "clusterBvh", true);
  }

uint32_t ClusterPagePool::poolBudgetMb() {
  static const uint32_t mb = []() -> uint32_t {
    uint32_t v = 384u;
    if(Settings::exists() && Settings::has("INTERNAL", "clusterPoolMb")) {
      const int iniVal = Settings::getI("INTERNAL", "clusterPoolMb");
      if(iniVal > 0)
        v = uint32_t(iniVal);
      }
    if(const char* env = std::getenv("OPENGOTHIC_CLUSTER_POOL_MB"); env!=nullptr && *env!='\0') {
      char* end = nullptr;
      const unsigned long parsed = std::strtoul(env, &end, 10);
      if(end!=env && *end=='\0' && parsed>0)
        v = uint32_t(parsed);
      }
    return std::clamp<uint32_t>(v, 16u, 2048u);
    }();
  return mb;
  }

ClusterPagePool& ClusterPagePool::inst() {
  static ClusterPagePool pool;
  return pool;
  }

ClusterLod::Graph ClusterPagePool::decodeRootProxyGraph(const MeshClusterLod::PagedMetadata& meta,
                                                        size_t submeshCount,
                                                        std::vector<uint32_t>& submeshMaxClustersOut) {
  ClusterLod::Graph graph;
  submeshMaxClustersOut.assign(submeshCount, 0u);
  if(meta.rootPageCount == 0u || meta.pages.empty())
    return graph;

  // Single terminal group so PackedMesh builds a clean contiguous proxy mesh with no flat cluster levels.
  ClusterLod::Sphere whole {{0.f, 0.f, 0.f}, 0.f};
  for(uint32_t pid = 0; pid < meta.rootPageCount; ++pid) {
    const auto& s = meta.pages[pid].bounds;
    if(pid == 0u) {
      whole = s;
      } else {
      const float dx = s.center[0] - whole.center[0];
      const float dy = s.center[1] - whole.center[1];
      const float dz = s.center[2] - whole.center[2];
      const float d  = std::sqrt(dx * dx + dy * dy + dz * dz);
      whole.radius = std::max(whole.radius, d + s.radius);
      }
    }
  graph.groups.push_back({whole, std::numeric_limits<float>::infinity()});

  // Estimate per-submesh max clusters conservatively (used to size DrawCommands payload capacity).
  // Use total asset clusterCount divided across submeshes, or exact count if single-submesh.
  const uint32_t approxMaxPerSub = std::max<uint32_t>(1u, meta.clusterCount);
  for(auto& m : submeshMaxClustersOut)
    m = approxMaxPerSub;

  for(uint32_t pid = 0; pid < meta.rootPageCount; ++pid) {
    const auto& ph = meta.pages[pid];
    std::span<const uint8_t> pageBytes(meta.rootPagesBlob.data() + ph.blobOffset, ph.byteSize);
    for(uint32_t ci = 0; ci < ph.clusterCount; ++ci) {
      ClusterPages::DecodedCluster dc;
      if(!ClusterPages::decodeCluster(pageBytes, ci, dc) || dc.meta.material >= submeshCount)
        continue;
      if(dc.isVoxel) {
        ClusterVoxels::VoxelCluster vc;
        uint32_t gIdx = 0u;
        if(ClusterVoxels::decodeVoxelCluster(pageBytes, ci, vc, gIdx))
          ClusterVoxels::appendVoxelProxyToGraph(vc, graph, 0u);
        continue;
        }
      ClusterLod::Cluster c = dc.meta;
      c.level        = 0u;
      c.refinedGroup = ClusterLod::NoGroup;
      c.parentGroup  = 0u;
      c.vertexOffset = uint32_t(graph.vertexIndices.size());
      c.indexOffset  = uint32_t(graph.indices.size());
      for(const auto& v : dc.vertices) {
        graph.vertexIndices.push_back(uint32_t(graph.vertices.size()));
        graph.vertices.push_back(v);
        }
      graph.indices.insert(graph.indices.end(), dc.indices.begin(), dc.indices.end());
      graph.clusters.push_back(c);
      }
    }
  return graph;
  }

ClusterPagePool::ClusterPagePool()
  : lru_(poolBudgetMb() * 16u, FramesInFlight) {
  }

ClusterPagePool::~ClusterPagePool() {
  stopIoWorker();
  }

void ClusterPagePool::stopIoWorker() {
  {
    std::lock_guard<std::mutex> lk(ioMutex_);
    ioStop_ = true;
  }
  ioCv_.notify_all();
  if(ioThread_.joinable())
    ioThread_.join();
  }

void ClusterPagePool::resetDevice() {
  stopIoWorker();
  {
    std::lock_guard<std::mutex> ioLk(ioMutex_);
    ioPending_.clear();
    ioCompleted_.clear();
    ioStop_ = false;
  }
  std::lock_guard<std::mutex> lk(mutex_);
  if(totalUploads_ > 0u) {
    Log::i("[cluster-pool] summary: mode=", bvhEnabled() ? "bvh" : "flat",
           ", capacity=", uint64_t(size_t(poolCapacitySlots_) * ClusterPages::PageSizeBytes / (1024u * 1024u)),
           " MiB / budget=", uint64_t(poolBudgetMb()), " MiB, resident=", uint64_t(lru_.residentCount()),
           " (root=", uint64_t(lru_.rootResidentCount()), "), uploads=", totalUploads_,
           ", evictions=", lru_.evictionCount(), ", tasks=", uint64_t(lastTaskCount_));
    }
  dummySsbo_         = {};
  poolGpu_           = {};
  pageTableGpu_      = {};
  groupChildPageGpu_ = {};
  bvhNodesGpu_       = {};
  instancesGpu_      = {};
  matLutGpu_         = {};
  pageTasksGpu_      = {};
  ownerInstIdsGpu_   = {};
  rigBonesGpu_       = {};
  rigJobsGpu_        = {};
  rigInstMapGpu_     = {};
  treePoseMetaGpu_   = {};
  treePosesGpu_      = {};
  treePoseAllocGpu_  = {};
  treePoseAllocZeroGpu_ = {};
  treePoseCapacityBones_ = 0u;
  bvhIndirectGpu_    = {};
  bvhIndirectZeroGpu_= {};
  bvhLeavesGpu_      = {};
  vsmInstSliceGpu_   = {};
  vsmInstPagesGpu_   = {};
  vsmCutClustersGpu_ = {};
  vsmDispClustersGpu_= {};
  vsmDispIndGpu_     = {};
  vsmDispIndZeroGpu_ = {};
  vsmDispCap_        = 0u;
  vsmVoxelClustersGpu_ = {};
  vsmVoxelIndGpu_      = {};
  vsmVoxelIndZeroGpu_  = {};
  vsmVoxelCap_         = 0u;
  visDrawIndirectGpu_      = {};
  visDrawIndirectPass2Gpu_ = {};
  visDrawIndirectZeroGpu_  = {};
  visPayloadGpu_           = {};
  visIndexListsGpu_        = {};
  visDisoccludedGpu_       = {};
  visPayloadCap_           = 0u;
  pagePriorityGpu_   = {};
  for(uint32_t i=0; i<FramesInFlight; ++i) {
    feedbackRead_[i]      = {};
    uploadStaging_[i]     = {};
    uploadSlotStaging_[i] = {};
    feedbackReadWords_[i] = 0;
    feedbackWritten_[i]   = false;
    }
  feedbackScratch_      = {};
  scratchRequests_      = {};
  scratchToQueue_       = {};
  scratchReady_         = {};
  scratchUploadBytes_   = {};
  scratchUploadSlots_   = {};
  scratchDeferred_      = {};
  scratchOwnerGroups_   = {};
  scratchOwnerLookup_   = {};
  poolCapacitySlots_ = 0;
  lastTaskCount_     = 0;
  totalUploads_      = 0;
  std::fill(pageInFlight_.begin(), pageInFlight_.end(), 0u);
  pageTableDirty_      = !pageTableCpu_.empty();
  groupChildPageDirty_ = !groupChildPageCpu_.empty();
  bvhNodesDirty_       = !bvhNodesCpu_.empty();
  instancesDirty_      = !instancesCpu_.empty();
  matLutDirty_         = !matLutCpu_.empty();
  ownerInstDirty_      = !instancesCpu_.empty();
  rigBonesDirty_       = !rigBonesCpu_.empty();
  rigJobsDirty_        = !rigJobsCpu_.empty();
  rigInstMapDirty_     = !rigInstMapCpu_.empty();
  pageTasksValid_      = false;
  visQueueReady_       = false;
  }

void ClusterPagePool::ensureDummyBuffers() const {
  if(!dummySsbo_.isEmpty() || !Resources::hasGraphicsDevice())
    return;
  const uint32_t zero[52] = {};
  dummySsbo_ = Resources::device().ssbo(zero, sizeof(zero));
  }

void ClusterPagePool::ensureBvhScratchBuffers(bool forVsm, uint32_t minLeaves, uint32_t minVsmCuts) {
  auto& device = Resources::device();
  if(bvhIndirectGpu_.isEmpty()) {
    const uint32_t initCtrl[16] = {
      0u, 1u, 1u, 0u, // [0..2] eval dispatchIndirect, [3] leafCount
      0u, 1u, 1u, 0u, // [4..6] vsmEmit dispatchIndirect, [7] vsmCutCount
      0u, 0u, 0u, 0u, // [8] vsmInstPagesCursor, [9] vsmCutOverflow
      0u, 0u, 0u, 0u,
      };
    bvhIndirectZeroGpu_ = device.ssbo(initCtrl, sizeof(initCtrl));
    bvhIndirectGpu_     = device.ssbo(BufferHeap::Device, Uninitialized, sizeof(initCtrl));
    }
  const size_t leafBytes = std::max<size_t>(262144u, size_t(minLeaves)) * 16u;
  if(bvhLeavesGpu_.byteSize() < leafBytes) {
    Resources::recycle(std::move(bvhLeavesGpu_));
    bvhLeavesGpu_ = device.ssbo(BufferHeap::Device, Uninitialized, leafBytes);
    }
  if(forVsm) {
    const size_t sliceBytes = std::max<size_t>(1024u, instancesCpu_.size()) * 8u;
    if(vsmInstSliceGpu_.byteSize() < sliceBytes) {
      Resources::recycle(std::move(vsmInstSliceGpu_));
      vsmInstSliceGpu_ = device.ssbo(BufferHeap::Device, Uninitialized, sliceBytes);
      }
    constexpr size_t MaxVsmInstPages = 262144u; // 1 MiB
    if(vsmInstPagesGpu_.isEmpty())
      vsmInstPagesGpu_ = device.ssbo(BufferHeap::Device, Uninitialized, MaxVsmInstPages * sizeof(uint32_t));
    const size_t cutBytes = std::max<size_t>(262144u, size_t(minVsmCuts)) * 32u;
    if(vsmCutClustersGpu_.byteSize() < cutBytes) {
      Resources::recycle(std::move(vsmCutClustersGpu_));
      vsmCutClustersGpu_ = device.ssbo(BufferHeap::Device, Uninitialized, cutBytes);
      }
    }
  }

void ClusterPagePool::ensureVisBufferQueues() {
  auto& device = Resources::device();
  if(visDrawIndirectGpu_.isEmpty()) {
    // [0..3]   VkDrawIndirectCommand {192, hwCount, 0, 0}
    // [4..7]   VkDrawMeshTasksIndirectCommandEXT {hwCount, 1, 1, overflowCount}
    // [8..10]  VkDispatchIndirectCommand {swGroupsX, 1, 1}
    // [11]     swCount, [12] visTotalCount, [13] disocCount, [14] dispClusterCount, [15] reserved
    // [16..18] VkDispatchIndirectCommand {disocGroupsX, 1, 1}, [19] reserved
    // [20..22] VkDispatchIndirectCommand {dispClusterGroupsX, 1, 1}, [23] reserved
    // [24..27] VkDrawIndirectCommand {192, hw2SidedCount, 0, 0}
    // [28..31] VkDrawMeshTasksIndirectCommandEXT {hw2SidedCount, 1, 1, 0}
    // [32..35] VkDrawIndirectCommand {192, hwAt1SidedCount, 0, 0}
    // [36..39] VkDrawMeshTasksIndirectCommandEXT {hwAt1SidedCount, 1, 1, 0}
    // [40..43] VkDrawIndirectCommand {192, hwAt2SidedCount, 0, 0}
    // [44..47] VkDrawMeshTasksIndirectCommandEXT {hwAt2SidedCount, 1, 1, 0}
    // [48..50] VkDispatchIndirectCommand {swAtGroupsX, 1, 1}
    // [51]     swAtCount
    // [52..54] VkDispatchIndirectCommand {voxelGroupsX, 1, 1}
    // [55]     voxelCount
    const uint32_t initVis[56] = {
      192u, 0u, 0u, 0u,
      0u,   1u, 1u, 0u,
      0u,   1u, 1u, 0u,
      0u,   0u, 0u, 0u,
      0u,   1u, 1u, 0u,
      0u,   1u, 1u, 0u,
      192u, 0u, 0u, 0u,
      0u,   1u, 1u, 0u,
      192u, 0u, 0u, 0u,
      0u,   1u, 1u, 0u,
      192u, 0u, 0u, 0u,
      0u,   1u, 1u, 0u,
      0u,   1u, 1u, 0u,
      0u,   1u, 1u, 0u,
      };
    visDrawIndirectZeroGpu_  = device.ssbo(initVis, sizeof(initVis));
    visDrawIndirectGpu_      = device.ssbo(BufferHeap::Device, Uninitialized, sizeof(initVis));
    visDrawIndirectPass2Gpu_ = device.ssbo(BufferHeap::Device, Uninitialized, sizeof(initVis));
    }
  if(visPayloadGpu_.isEmpty()) {
    // 2D mesh dispatch (X <= 32768, Y <= 32) supports up to 1,048,576+ clusters even on
    // GPUs with meshlets.maxGroups.x == 65,535 (e.g. NVIDIA RTX 3080).
    uint32_t cap = (poolBudgetMb() >= 256u) ? 1048576u : 524288u;
    if(Settings::exists() && Settings::has("INTERNAL", "visPayloadCap")) {
      const int iniVal = Settings::getI("INTERNAL", "visPayloadCap");
      if(iniVal > 0)
        cap = uint32_t(iniVal);
      }
    if(const char* env = std::getenv("OPENGOTHIC_VIS_PAYLOAD_CAP"); env!=nullptr && *env!='\0') {
      char* end = nullptr;
      const long long parsed = std::strtoll(env, &end, 10);
      if(end!=env && *end=='\0' && parsed>0)
        cap = uint32_t(std::clamp<long long>(parsed, 65536ll, 2097152ll));
      }
    cap                = std::clamp<uint32_t>(cap, 65536u, 2097152u);
    visPayloadCap_     = cap;
    visPayloadGpu_     = device.ssbo(BufferHeap::Device, Uninitialized, size_t(cap) * 16u);
    visIndexListsGpu_  = device.ssbo(BufferHeap::Device, Uninitialized, size_t(cap) * 8u * sizeof(uint32_t));
    visDisoccludedGpu_ = device.ssbo(BufferHeap::Device, Uninitialized, size_t(cap) * 16u);
    }
  }

const StorageBuffer& ClusterPagePool::poolSsbo() const {
  ensureDummyBuffers();
  return !poolGpu_.isEmpty() ? poolGpu_ : dummySsbo_;
  }

const StorageBuffer& ClusterPagePool::visDrawIndirectSsbo() const {
  ensureDummyBuffers();
  return !visDrawIndirectGpu_.isEmpty() ? visDrawIndirectGpu_ : dummySsbo_;
  }

const StorageBuffer& ClusterPagePool::visDrawIndirectPass2Ssbo() const {
  ensureDummyBuffers();
  return !visDrawIndirectPass2Gpu_.isEmpty() ? visDrawIndirectPass2Gpu_ : dummySsbo_;
  }

const StorageBuffer& ClusterPagePool::visPayloadSsbo() const {
  ensureDummyBuffers();
  return !visPayloadGpu_.isEmpty() ? visPayloadGpu_ : dummySsbo_;
  }

const StorageBuffer& ClusterPagePool::visIndexListsSsbo() const {
  ensureDummyBuffers();
  return !visIndexListsGpu_.isEmpty() ? visIndexListsGpu_ : dummySsbo_;
  }

const StorageBuffer& ClusterPagePool::treePoseInstMapSsbo() const {
  ensureDummyBuffers();
  return !rigInstMapGpu_.isEmpty() ? rigInstMapGpu_ : dummySsbo_;
  }

const StorageBuffer& ClusterPagePool::treePoseMetaSsbo() const {
  ensureDummyBuffers();
  return !treePoseMetaGpu_.isEmpty() ? treePoseMetaGpu_ : dummySsbo_;
  }

const StorageBuffer& ClusterPagePool::treePosesSsbo() const {
  ensureDummyBuffers();
  return !treePosesGpu_.isEmpty() ? treePosesGpu_ : dummySsbo_;
  }

bool ClusterPagePool::hasRiggedTrees() const {
  std::lock_guard<std::mutex> lk(mutex_);
  return !rigJobsCpu_.empty() && !rigBonesCpu_.empty();
  }

const StorageBuffer& ClusterPagePool::bvhNodesSsbo() const {
  ensureDummyBuffers();
  return !bvhNodesGpu_.isEmpty() ? bvhNodesGpu_ : dummySsbo_;
  }

const StorageBuffer& ClusterPagePool::pageTableSsbo() const {
  ensureDummyBuffers();
  return !pageTableGpu_.isEmpty() ? pageTableGpu_ : dummySsbo_;
  }

const StorageBuffer& ClusterPagePool::groupChildPageSsbo() const {
  ensureDummyBuffers();
  return !groupChildPageGpu_.isEmpty() ? groupChildPageGpu_ : dummySsbo_;
  }

const StorageBuffer& ClusterPagePool::instancesSsbo() const {
  ensureDummyBuffers();
  return !instancesGpu_.isEmpty() ? instancesGpu_ : dummySsbo_;
  }

std::shared_ptr<ClusterPagePool::Asset> ClusterPagePool::registerAsset(MeshClusterLod::PagedMetadata&& meta,
                                                                       std::vector<uint32_t> submeshMaxClusters) {
  std::lock_guard<std::mutex> lk(mutex_);
  if(!lru_.canReserveRoots(meta.rootPageCount)) {
    Log::i("[cluster-pool] root budget exhausted (", uint64_t(lru_.reservedRoots()), "+",
           uint64_t(meta.rootPageCount), " > ", uint64_t(lru_.maxSlots()),
           " slots); falling back to resident mesh");
    return nullptr;
    }

  const uint32_t assetId         = uint32_t(assets_.size());
  const uint32_t pageTableOffset = lru_.pageTableSize();
  const uint32_t groupOffset     = uint32_t(groupChildPageCpu_.size());
  const uint32_t bvhNodeOffset   = uint32_t(bvhNodesCpu_.size());

  // Register every page in ClusterPageLru with global dependency IDs.
  for(uint32_t pid=0; pid<meta.pages.size(); ++pid) {
    const auto& ph = meta.pages[pid];
    std::vector<uint32_t> globalDeps;
    globalDeps.reserve(ph.depCount);
    for(uint32_t d=0; d<ph.depCount; ++d)
      globalDeps.push_back(pageTableOffset + meta.pageDeps[ph.depOffset + d]);
    lru_.registerPage(pid < meta.rootPageCount, std::move(globalDeps));
    pageTableCpu_.push_back(ClusterPages::InvalidIndex);
    pageInFlight_.push_back(0u);
    }

  groupChildPageCpu_.insert(groupChildPageCpu_.end(), meta.groupChildPage.begin(), meta.groupChildPage.end());
  bvhNodesCpu_.insert(bvhNodesCpu_.end(), meta.bvhNodes.begin(), meta.bvhNodes.end());
  pageTableDirty_      = true;
  groupChildPageDirty_ = true;
  bvhNodesDirty_       = true;

  // Queue Root Pages for immediate GPU upload before first draw (guaranteed resident -> 0 holes!).
  {
    std::lock_guard<std::mutex> ioLk(ioMutex_);
    for(uint32_t pid=0; pid<meta.rootPageCount; ++pid) {
      const auto& ph = meta.pages[pid];
      CompletedPage cp;
      cp.globalPageId = pageTableOffset + pid;
      cp.isRoot       = true;
      cp.bytes.assign(ClusterPages::PageSizeBytes, 0u);
      std::memcpy(cp.bytes.data(), meta.rootPagesBlob.data() + ph.blobOffset, ph.byteSize);
      ioCompleted_.push_back(std::move(cp));
      }
    if(!ioThread_.joinable() && !ioStop_)
      ioThread_ = std::thread(&ClusterPagePool::ioWorkerLoop, this);
  }

  uint32_t bvhLeafCount = 0u;
  for(const auto& node : meta.bvhNodes)
    for(const auto& ch : node.children)
      if(ch.isValid() && ch.isLeaf())
        ++bvhLeafCount;

  AssetRecord rec;
  rec.alive              = true;
  rec.filePath           = std::move(meta.filePath);
  rec.pageBlobFileOffset = meta.pageBlobFileOffset;
  rec.positionStep       = meta.positionStep;
  rec.pageTableOffset    = pageTableOffset;
  rec.groupOffset        = groupOffset;
  rec.bvhNodeOffset      = bvhNodeOffset;
  rec.pageCount          = uint32_t(meta.pages.size());
  rec.rootPageCount      = meta.rootPageCount;
  rec.clusterCount       = meta.clusterCount;
  rec.groupCount         = uint32_t(meta.groups.size());
  rec.bvhLeafCount       = bvhLeafCount;
  rec.pages              = std::move(meta.pages);
  rec.pageDeps           = std::move(meta.pageDeps);
  assets_.push_back(std::move(rec));
  if(assets_.back().pageCount > 0u)
    assetPageRanges_.push_back({pageTableOffset + assets_.back().pageCount, assetId});

  const bool     hasTreeRig        = meta.hasTreeRig();
  const bool     offlineWindBounds = meta.hasOfflineWindBounds();
  const uint32_t rigBoneOffset     = uint32_t(rigBonesCpu_.size());
  const uint32_t rigBoneCount      = uint32_t(meta.rigBones.size());
  const float    rigHeightCm       = meta.rigHeightCm;
  const float    rigMaxWindTravel  = meta.rigMaxWindTravelCm;
  if(hasTreeRig) {
    rigBonesCpu_.insert(rigBonesCpu_.end(), meta.rigBones.begin(), meta.rigBones.end());
    rigBonesDirty_ = true;
    }

  auto handle = std::make_shared<Asset>();
  handle->assetId            = assetId;
  handle->pageTableOffset    = pageTableOffset;
  handle->groupOffset        = groupOffset;
  handle->bvhNodeOffset      = bvhNodeOffset;
  handle->pageCount          = assets_.back().pageCount;
  handle->rootPageCount      = assets_.back().rootPageCount;
  handle->clusterCount       = assets_.back().clusterCount;
  handle->hasTreeRig         = hasTreeRig;
  handle->offlineWindBounds  = offlineWindBounds;
  handle->rigBoneOffset      = rigBoneOffset;
  handle->rigBoneCount       = rigBoneCount;
  handle->rigHeightCm        = rigHeightCm;
  handle->rigMaxWindTravelCm = rigMaxWindTravel;
  handle->hasVoxels          = meta.hasVoxels();
  handle->submeshMaxClusters = std::move(submeshMaxClusters);
  return handle;
  }

std::shared_ptr<ClusterPagePool::Asset> ClusterPagePool::registerLandscapeAsset(ClusterPages::Asset&& asset,
                                                                                const std::filesystem::path& filePath,
                                                                                uint64_t pageBlobFileOffset) {
  if(asset.pages.empty() || asset.bvhNodes.empty() || asset.rootPageCount == 0u)
    return nullptr;
  MeshClusterLod::PagedMetadata meta;
  meta.filePath           = filePath;
  meta.pageBlobFileOffset = pageBlobFileOffset;
  meta.positionStep       = asset.positionStep;
  meta.clusterCount       = asset.clusterCount;
  meta.groups             = std::move(asset.groups);
  meta.groupChildPage     = std::move(asset.groupChildPage);
  meta.bvhNodes           = std::move(asset.bvhNodes);
  meta.pages              = std::move(asset.pages);
  meta.pageDeps           = std::move(asset.pageDeps);
  if(filePath.empty()) {
    // In-memory cooked chunk (e.g. unit test without disk .wcb): upload all pages as root pages.
    meta.rootPageCount = uint32_t(meta.pages.size());
    meta.rootPagesBlob = std::move(asset.pageBlob);
    } else {
    meta.rootPageCount = asset.rootPageCount;
    size_t rootEnd = 0u;
    for(uint32_t pid = 0u; pid < meta.rootPageCount && pid < meta.pages.size(); ++pid)
      rootEnd = std::max(rootEnd, size_t(meta.pages[pid].blobOffset) + size_t(meta.pages[pid].byteSize));
    if(rootEnd > asset.pageBlob.size())
      return nullptr;
    meta.rootPagesBlob.assign(asset.pageBlob.begin(), asset.pageBlob.begin() + ptrdiff_t(rootEnd));
    }
  return registerAsset(std::move(meta), {});
  }

void ClusterPagePool::unregisterAsset(uint32_t assetId) {
  std::lock_guard<std::mutex> lk(mutex_);
  if(assetId >= assets_.size() || !assets_[assetId].alive)
    return;
  auto& rec = assets_[assetId];
  // Unregister streaming leaves before ancestors so child counts cleanly reach zero.
  for(uint32_t i=rec.pageCount; i>0; --i) {
    const uint32_t gid = rec.pageTableOffset + (i - 1u);
    lru_.unregisterPage(gid);
    if(gid < pageTableCpu_.size())
      pageTableCpu_[gid] = ClusterPages::InvalidIndex;
    if(gid < pageInFlight_.size())
      pageInFlight_[gid] = 0u;
    }
  rec.alive = false;
  rec.pages.clear();
  rec.pageDeps.clear();
  pageTableDirty_ = true;
  ownerInstDirty_ = true;
  pageTasksValid_ = false;
  }

uint32_t ClusterPagePool::addInstance(const void* ownerTag, const Asset& asset, uint32_t instanceId, uint32_t bucketId,
                                      uint32_t commandId, uint32_t materialIndex, bool isLandscape,
                                      bool visBufferEligible) {
  std::lock_guard<std::mutex> lk(mutex_);
  // Phase 5.2 Per-Chunk Material LUT: coalesce all solid materials of a landscape chunk asset
  // into a single PagedInstance (10-15x fewer BVH traversals in VisBuffer-Cull & VSM).
  if(isLandscape && instanceId == ClusterPages::InvalidIndex && visBufferEligible &&
     materialIndex != ClusterPages::InvalidIndex && materialIndex < 4096u &&
     materialIndex < asset.submeshMaxClusters.size()) {
    const std::pair<const void*, uint32_t> key{ownerTag, asset.assetId};
    uint32_t gpuId = InvalidInstance;
    if(const auto it = chunkLutByOwnerAsset_.find(key); it != chunkLutByOwnerAsset_.end()) {
      gpuId = it->second;
      } else {
      if(!freeInstances_.empty()) {
        gpuId = freeInstances_.back();
        freeInstances_.pop_back();
        } else {
        gpuId = uint32_t(instancesCpu_.size());
        instancesCpu_.emplace_back();
        instanceOwners_.push_back(nullptr);
        }
      const uint32_t lutCount  = uint32_t(asset.submeshMaxClusters.size());
      const uint32_t lutOffset = uint32_t(matLutCpu_.size());
      matLutCpu_.resize(size_t(lutOffset) + size_t(lutCount));
      matLutSaved_.resize(size_t(lutOffset) + size_t(lutCount));
      matLutActive_.resize(size_t(lutOffset) + size_t(lutCount), 0u);

      GpuInstance gi {};
      gi.assetId         = asset.assetId;
      gi.instanceId      = ClusterPages::InvalidIndex;
      gi.bucketId        = lutOffset;
      gi.commandId       = lutCount;
      gi.materialIndex   = ClusterPages::InvalidIndex;
      gi.bvhRootNode     = asset.bvhNodeOffset;
      gi.pageTableOffset = asset.pageTableOffset;
      gi.groupOffset     = asset.groupOffset;
      gi.pageCount       = asset.pageCount;
      gi.rootPageCount   = asset.rootPageCount;
      gi.flags           = 1u | 2u | 8u | 64u | (asset.offlineWindBounds ? 32u : 0u);
      gi.rigPoseRef      = 0u;
      instancesCpu_[gpuId]  = gi;
      instanceOwners_[gpuId] = ownerTag;
      chunkLutByOwnerAsset_[key] = gpuId;
      chunkLutByGpuInst_[gpuId]  = {gpuId, lutOffset, lutCount, 0u, 0u, ownerTag, asset.assetId};
      instancesDirty_ = true;
      ownerInstDirty_ = true;
      pageTasksValid_ = false;
      }
    auto& grp = chunkLutByGpuInst_[gpuId];
    const uint32_t slot = grp.lutOffset + materialIndex;
    matLutSaved_[slot]  = {bucketId, commandId};
    matLutCpu_[slot]    = {bucketId, commandId};
    matLutActive_[slot] = 1u;
    ++grp.refCount;
    ++grp.activeCount;
    if((instancesCpu_[gpuId].flags & 1u) == 0u) {
      instancesCpu_[gpuId].flags |= 1u;
      instancesDirty_ = true;
      ownerInstDirty_ = true;
      pageTasksValid_ = false;
      }
    matLutDirty_ = true;
    return MatLutHandleBit | ((gpuId & 0x7FFFFu) << 12u) | (materialIndex & 0xFFFu);
    }

  uint32_t id = InvalidInstance;
  if(!freeInstances_.empty()) {
    id = freeInstances_.back();
    freeInstances_.pop_back();
    } else {
    id = uint32_t(instancesCpu_.size());
    instancesCpu_.emplace_back();
    instanceOwners_.push_back(nullptr);
    }
  GpuInstance gi {};
  gi.assetId         = asset.assetId;
  gi.instanceId      = instanceId;
  gi.bucketId        = bucketId;
  gi.commandId       = commandId;
  gi.materialIndex   = materialIndex;
  gi.bvhRootNode     = asset.bvhNodeOffset;
  gi.pageTableOffset = asset.pageTableOffset;
  gi.groupOffset     = asset.groupOffset;
  gi.pageCount       = asset.pageCount;
  gi.rootPageCount   = asset.rootPageCount;
  gi.flags           = 1u | (isLandscape ? 2u : 0u) | (visBufferEligible ? 8u : 0u) |
                       (asset.offlineWindBounds ? 32u : 0u);
  gi.rigPoseRef      = 0u;
  if(asset.hasTreeRig && instanceId != ClusterPages::InvalidIndex) {
    uint32_t jobIdx = ClusterPages::InvalidIndex;
    if(const auto it = instToRigJob_.find(instanceId); it != instToRigJob_.end()) {
      jobIdx = it->second;
      ++rigJobRefCounts_[jobIdx];
      ++rigJobActiveCounts_[jobIdx];
      rigJobsCpu_[jobIdx].boneCountAndActive |= 0x10000u;
      rigJobsDirty_ = true;
      } else {
      if(!freeRigJobs_.empty()) {
        jobIdx = freeRigJobs_.back();
        freeRigJobs_.pop_back();
        } else {
        jobIdx = uint32_t(rigJobsCpu_.size());
        rigJobsCpu_.emplace_back();
        rigJobRefCounts_.push_back(0u);
        rigJobActiveCounts_.push_back(0u);
        }
      TreeRigJob job;
      job.instanceId         = instanceId;
      job.boneOffset         = asset.rigBoneOffset;
      job.boneCountAndActive = (asset.rigBoneCount & 0xFFFFu) | 0x10000u;
      std::memcpy(&job.heightBits, &asset.rigHeightCm, sizeof(float));
      rigJobsCpu_[jobIdx]         = job;
      rigJobRefCounts_[jobIdx]    = 1u;
      rigJobActiveCounts_[jobIdx] = 1u;
      instToRigJob_[instanceId]   = jobIdx;
      if(rigInstMapCpu_.size() <= instanceId)
        rigInstMapCpu_.resize(size_t(instanceId) + 1u, 0u);
      rigInstMapCpu_[instanceId] = jobIdx + 1u;
      rigJobsDirty_    = true;
      rigInstMapDirty_ = true;
      }
    gi.rigPoseRef = jobIdx + 1u;
    }
  instancesCpu_[id]  = gi;
  instanceOwners_[id] = ownerTag;
  instancesDirty_    = true;
  ownerInstDirty_    = true;
  pageTasksValid_    = false;
  return id;
  }

void ClusterPagePool::updateInstanceBinding(uint32_t pagedInstanceId, uint32_t bucketId, uint32_t commandId) {
  std::lock_guard<std::mutex> lk(mutex_);
  if((pagedInstanceId & MatLutHandleBit) != 0u) {
    const uint32_t gpuId  = (pagedInstanceId >> 12u) & 0x7FFFFu;
    const uint32_t matIdx = pagedInstanceId & 0xFFFu;
    const auto it = chunkLutByGpuInst_.find(gpuId);
    if(it == chunkLutByGpuInst_.end() || matIdx >= it->second.lutCount)
      return;
    const uint32_t slot = it->second.lutOffset + matIdx;
    if(matLutSaved_[slot].bucketId != bucketId || matLutSaved_[slot].commandId != commandId) {
      matLutSaved_[slot] = {bucketId, commandId};
      if(matLutActive_[slot] != 0u) {
        matLutCpu_[slot] = {bucketId, commandId};
        matLutDirty_ = true;
        }
      }
    return;
    }
  if(pagedInstanceId >= instancesCpu_.size())
    return;
  auto& gi = instancesCpu_[pagedInstanceId];
  if(gi.bucketId != bucketId || gi.commandId != commandId) {
    gi.bucketId  = bucketId;
    gi.commandId = commandId;
    instancesDirty_ = true;
    }
  }

void ClusterPagePool::setInstanceActive(uint32_t pagedInstanceId, bool active) {
  std::lock_guard<std::mutex> lk(mutex_);
  if((pagedInstanceId & MatLutHandleBit) != 0u) {
    const uint32_t gpuId  = (pagedInstanceId >> 12u) & 0x7FFFFu;
    const uint32_t matIdx = pagedInstanceId & 0xFFFu;
    const auto it = chunkLutByGpuInst_.find(gpuId);
    if(it == chunkLutByGpuInst_.end() || matIdx >= it->second.lutCount)
      return;
    auto& grp = it->second;
    const uint32_t slot = grp.lutOffset + matIdx;
    const uint8_t want = active ? 1u : 0u;
    if(matLutActive_[slot] == want)
      return;
    matLutActive_[slot] = want;
    if(active) {
      matLutCpu_[slot] = matLutSaved_[slot];
      ++grp.activeCount;
      } else {
      matLutCpu_[slot] = {ClusterPages::InvalidIndex, ClusterPages::InvalidIndex};
      if(grp.activeCount > 0u)
        --grp.activeCount;
      }
    matLutDirty_ = true;
    const uint32_t prevFlags = instancesCpu_[gpuId].flags;
    const uint32_t nextFlags = (grp.activeCount > 0u) ? (prevFlags | 1u) : (prevFlags & ~1u);
    if(prevFlags != nextFlags) {
      instancesCpu_[gpuId].flags = nextFlags;
      instancesDirty_ = true;
      ownerInstDirty_ = true;
      pageTasksValid_ = false;
      }
    return;
    }
  if(pagedInstanceId >= instancesCpu_.size())
    return;
  const uint32_t prevFlags = instancesCpu_[pagedInstanceId].flags;
  const uint32_t nextFlags = active ? (prevFlags | 1u) : (prevFlags & ~1u);
  if(prevFlags != nextFlags) {
    instancesCpu_[pagedInstanceId].flags = nextFlags;
    const uint32_t rigRef = instancesCpu_[pagedInstanceId].rigPoseRef;
    if(rigRef != 0u && (rigRef - 1u) < rigJobsCpu_.size()) {
      const uint32_t jobIdx = rigRef - 1u;
      if(active)
        ++rigJobActiveCounts_[jobIdx];
      else if(rigJobActiveCounts_[jobIdx] > 0u)
        --rigJobActiveCounts_[jobIdx];
      if(rigJobActiveCounts_[jobIdx] > 0u)
        rigJobsCpu_[jobIdx].boneCountAndActive |= 0x10000u;
      else
        rigJobsCpu_[jobIdx].boneCountAndActive &= 0xFFFFu;
      rigJobsDirty_ = true;
      }
    instancesDirty_ = true;
    ownerInstDirty_ = true;
    pageTasksValid_ = false;
    }
  }

void ClusterPagePool::setInstanceShadowOnly(uint32_t pagedInstanceId, bool shadowOnly) {
  std::lock_guard<std::mutex> lk(mutex_);
  if((pagedInstanceId & MatLutHandleBit) != 0u)
    return;
  if(pagedInstanceId >= instancesCpu_.size())
    return;
  const uint32_t nextFlags = shadowOnly ? (instancesCpu_[pagedInstanceId].flags | 4u)
                                        : (instancesCpu_[pagedInstanceId].flags & ~4u);
  if(instancesCpu_[pagedInstanceId].flags != nextFlags) {
    instancesCpu_[pagedInstanceId].flags = nextFlags;
    instancesDirty_ = true;
    ownerInstDirty_ = true;
    pageTasksValid_ = false;
    }
  }

void ClusterPagePool::setInstanceVisBuffer(uint32_t pagedInstanceId, bool visBufferEligible) {
  std::lock_guard<std::mutex> lk(mutex_);
  if((pagedInstanceId & MatLutHandleBit) != 0u)
    return;
  if(pagedInstanceId >= instancesCpu_.size())
    return;
  const uint32_t nextFlags = visBufferEligible ? (instancesCpu_[pagedInstanceId].flags | 8u)
                                               : (instancesCpu_[pagedInstanceId].flags & ~8u);
  if(instancesCpu_[pagedInstanceId].flags != nextFlags) {
    instancesCpu_[pagedInstanceId].flags = nextFlags;
    instancesDirty_ = true;
    }
  }

void ClusterPagePool::setInstanceDynamic(uint32_t pagedInstanceId, bool dynamic) {
  std::lock_guard<std::mutex> lk(mutex_);
  if((pagedInstanceId & MatLutHandleBit) != 0u)
    return;
  if(pagedInstanceId >= instancesCpu_.size())
    return;
  const uint32_t nextFlags = dynamic ? (instancesCpu_[pagedInstanceId].flags | 16u)
                                     : (instancesCpu_[pagedInstanceId].flags & ~16u);
  if(instancesCpu_[pagedInstanceId].flags != nextFlags) {
    instancesCpu_[pagedInstanceId].flags = nextFlags;
    instancesDirty_ = true;
    }
  }

void ClusterPagePool::resetVsmDispQueue(Encoder<CommandBuffer>& cmd) {
  std::lock_guard<std::mutex> lk(mutex_);
  auto& device = Resources::device();
  if(vsmDispClustersGpu_.isEmpty()) {
    constexpr uint32_t Cap = 65536u;
    const uint32_t initInd[4] = {0u, 1u, 1u, 0u};
    vsmDispCap_         = Cap;
    vsmDispClustersGpu_ = device.ssbo(BufferHeap::Device, Uninitialized, size_t(Cap) * 16u);
    vsmDispIndGpu_      = device.ssbo(BufferHeap::Device, Uninitialized, sizeof(initInd));
    vsmDispIndZeroGpu_  = device.ssbo(initInd, sizeof(initInd));
    }
  cmd.setFramebuffer({});
  cmd.setBinding(0, vsmDispIndGpu_);
  cmd.setBinding(1, vsmDispIndZeroGpu_);
  cmd.setPipeline(Shaders::inst().copyBuf);
  cmd.dispatchThreads(4u);
  }

void ClusterPagePool::resetVsmVoxelQueue(Encoder<CommandBuffer>& cmd) {
  std::lock_guard<std::mutex> lk(mutex_);
  auto& device = Resources::device();
  if(vsmVoxelClustersGpu_.isEmpty()) {
    constexpr uint32_t Cap = 65536u;
    // [0..3] VkDrawIndirectCommand {384 verts (64 bricks x 6), instanceCount=0, 0, 0}
    // [4..7] VkDrawMeshTasksIndirectCommandEXT {groupsX=0, groupsY=1, groupsZ=1, 0}
    // [8..11] {pairCount=0, 0, 0, 0}
    const uint32_t initInd[12] = {384u, 0u, 0u, 0u, 0u, 1u, 1u, 0u, 0u, 0u, 0u, 0u};
    vsmVoxelCap_         = Cap;
    vsmVoxelClustersGpu_ = device.ssbo(BufferHeap::Device, Uninitialized, size_t(Cap) * 16u);
    vsmVoxelIndGpu_      = device.ssbo(BufferHeap::Device, Uninitialized, sizeof(initInd));
    vsmVoxelIndZeroGpu_  = device.ssbo(initInd, sizeof(initInd));
    }
  cmd.setFramebuffer({});
  cmd.setBinding(0, vsmVoxelIndGpu_);
  cmd.setBinding(1, vsmVoxelIndZeroGpu_);
  cmd.setPipeline(Shaders::inst().copyBuf);
  cmd.dispatchThreads(12u);
  }

void ClusterPagePool::removeInstance(uint32_t pagedInstanceId) {
  std::lock_guard<std::mutex> lk(mutex_);
  if((pagedInstanceId & MatLutHandleBit) != 0u) {
    const uint32_t gpuId  = (pagedInstanceId >> 12u) & 0x7FFFFu;
    const uint32_t matIdx = pagedInstanceId & 0xFFFu;
    const auto it = chunkLutByGpuInst_.find(gpuId);
    if(it == chunkLutByGpuInst_.end() || matIdx >= it->second.lutCount)
      return;
    auto& grp = it->second;
    const uint32_t slot = grp.lutOffset + matIdx;
    if(matLutActive_[slot] != 0u && grp.activeCount > 0u)
      --grp.activeCount;
    matLutActive_[slot] = 0u;
    matLutSaved_[slot]  = {ClusterPages::InvalidIndex, ClusterPages::InvalidIndex};
    matLutCpu_[slot]    = {ClusterPages::InvalidIndex, ClusterPages::InvalidIndex};
    matLutDirty_        = true;
    if(grp.refCount > 0u)
      --grp.refCount;
    if(grp.refCount == 0u) {
      chunkLutByOwnerAsset_.erase({grp.ownerTag, grp.assetId});
      chunkLutByGpuInst_.erase(it);
      auto& gi = instancesCpu_[gpuId];
      gi.flags      = 0u;
      gi.assetId    = ClusterPages::InvalidIndex;
      gi.rigPoseRef = 0u;
      if(gpuId < instanceOwners_.size())
        instanceOwners_[gpuId] = nullptr;
      freeInstances_.push_back(gpuId);
      instancesDirty_ = true;
      ownerInstDirty_ = true;
      pageTasksValid_ = false;
      if(chunkLutByGpuInst_.empty()) {
        matLutCpu_.clear();
        matLutSaved_.clear();
        matLutActive_.clear();
        matLutDirty_ = false;
        }
      } else if(grp.activeCount == 0u && (instancesCpu_[gpuId].flags & 1u) != 0u) {
      instancesCpu_[gpuId].flags &= ~1u;
      instancesDirty_ = true;
      ownerInstDirty_ = true;
      pageTasksValid_ = false;
      }
    return;
    }
  if(pagedInstanceId >= instancesCpu_.size())
    return;
  auto& gi = instancesCpu_[pagedInstanceId];
  if(gi.rigPoseRef != 0u && (gi.rigPoseRef - 1u) < rigJobsCpu_.size()) {
    const uint32_t jobIdx = gi.rigPoseRef - 1u;
    if((gi.flags & 1u) != 0u && rigJobActiveCounts_[jobIdx] > 0u)
      --rigJobActiveCounts_[jobIdx];
    if(rigJobRefCounts_[jobIdx] > 0u)
      --rigJobRefCounts_[jobIdx];
    if(rigJobRefCounts_[jobIdx] == 0u) {
      const uint32_t instId = rigJobsCpu_[jobIdx].instanceId;
      instToRigJob_.erase(instId);
      if(instId < rigInstMapCpu_.size()) {
        rigInstMapCpu_[instId] = 0u;
        rigInstMapDirty_ = true;
        }
      rigJobsCpu_[jobIdx]         = {};
      rigJobActiveCounts_[jobIdx] = 0u;
      freeRigJobs_.push_back(jobIdx);
      } else if(rigJobActiveCounts_[jobIdx] == 0u) {
      rigJobsCpu_[jobIdx].boneCountAndActive &= 0xFFFFu;
      }
    rigJobsDirty_ = true;
    }
  gi.flags      = 0u;
  gi.assetId    = ClusterPages::InvalidIndex;
  gi.rigPoseRef = 0u;
  if(pagedInstanceId < instanceOwners_.size())
    instanceOwners_[pagedInstanceId] = nullptr;
  freeInstances_.push_back(pagedInstanceId);
  instancesDirty_ = true;
  ownerInstDirty_ = true;
  pageTasksValid_ = false;
  }

bool ClusterPagePool::hasActiveInstancesLocked(const void* ownerTag) const {
  for(size_t i=0; i<instancesCpu_.size(); ++i) {
    if((instancesCpu_[i].flags & 1u) == 0u)
      continue;
    if(ownerTag != nullptr && (i >= instanceOwners_.size() || instanceOwners_[i] != ownerTag))
      continue;
    return true;
    }
  return false;
  }

bool ClusterPagePool::hasVisBufferInstancesLocked(const void* ownerTag, uint32_t hiddenTypes) const {
  const bool hideStatic    = ((hiddenTypes >> DrawCommands::Static) & 1u) != 0u;
  const bool hideLandscape = ((hiddenTypes >> DrawCommands::Landscape) & 1u) != 0u;
  for(size_t i=0; i<instancesCpu_.size(); ++i) {
    const uint32_t f = instancesCpu_[i].flags;
    if((f & 9u) != 9u)
      continue;
    if((f & 4u) != 0u)
      continue;
    const bool isLand = (f & 2u) != 0u;
    if(isLand ? hideLandscape : hideStatic)
      continue;
    if(ownerTag != nullptr && (i >= instanceOwners_.size() || instanceOwners_[i] != ownerTag))
      continue;
    return true;
    }
  return false;
  }

bool ClusterPagePool::hasActiveInstances(const void* ownerTag) const {
  std::lock_guard<std::mutex> lk(mutex_);
  return hasActiveInstancesLocked(ownerTag);
  }

bool ClusterPagePool::hasVisBufferInstances(const void* ownerTag, uint32_t hiddenTypes) const {
  std::lock_guard<std::mutex> lk(mutex_);
  return hasVisBufferInstancesLocked(ownerTag, hiddenTypes);
  }

ClusterPagePool::CullBindingsSnapshot ClusterPagePool::cullBindingsSnapshot(const void* ownerTag,
                                                                            uint32_t hiddenTypes) const {
  std::lock_guard<std::mutex> lk(mutex_);
  ensureDummyBuffers();
  CullBindingsSnapshot snap;
  snap.pool                  = !poolGpu_.isEmpty() ? &poolGpu_ : &dummySsbo_;
  snap.visDrawIndirect       = !visDrawIndirectGpu_.isEmpty() ? &visDrawIndirectGpu_ : &dummySsbo_;
  snap.visDrawIndirectPass2  = !visDrawIndirectPass2Gpu_.isEmpty() ? &visDrawIndirectPass2Gpu_ : &dummySsbo_;
  snap.visPayload            = !visPayloadGpu_.isEmpty() ? &visPayloadGpu_ : &dummySsbo_;
  snap.visIndexLists         = !visIndexListsGpu_.isEmpty() ? &visIndexListsGpu_ : &dummySsbo_;
  snap.treePoseInstMap       = !rigInstMapGpu_.isEmpty() ? &rigInstMapGpu_ : &dummySsbo_;
  snap.treePoseMeta          = !treePoseMetaGpu_.isEmpty() ? &treePoseMetaGpu_ : &dummySsbo_;
  snap.treePoses             = !treePosesGpu_.isEmpty() ? &treePosesGpu_ : &dummySsbo_;
  snap.vsmDispClusters       = !vsmDispClustersGpu_.isEmpty() ? &vsmDispClustersGpu_ : &dummySsbo_;
  snap.vsmDispInd            = !vsmDispIndGpu_.isEmpty() ? &vsmDispIndGpu_ : &dummySsbo_;
  snap.vsmVoxelClusters      = !vsmVoxelClustersGpu_.isEmpty() ? &vsmVoxelClustersGpu_ : &dummySsbo_;
  snap.vsmVoxelInd           = !vsmVoxelIndGpu_.isEmpty() ? &vsmVoxelIndGpu_ : &dummySsbo_;
  snap.dummy                 = &dummySsbo_;
  snap.visPayloadCapacity    = visPayloadCap_;
  snap.vsmDispCapacity       = vsmDispCap_;
  snap.vsmVoxelCapacity      = vsmVoxelCap_;
  snap.vsmInstGroupCount     = (ownerTag != nullptr) ? vsmInstGroupCountLocked(ownerTag) : 0u;
  snap.visQueueReady         = visQueueReady_;
  snap.hasVsmDispQueue       = !vsmDispClustersGpu_.isEmpty() && !vsmDispIndGpu_.isEmpty();
  snap.hasVsmVoxelQueue      = !vsmVoxelClustersGpu_.isEmpty() && !vsmVoxelIndGpu_.isEmpty();
  snap.hasRiggedTrees        = !rigJobsCpu_.empty() && !rigBonesCpu_.empty();
  snap.hasActiveInstances    = hasActiveInstancesLocked(ownerTag);
  snap.hasVisBufferInstances = hasVisBufferInstancesLocked(ownerTag, hiddenTypes);
  return snap;
  }

ClusterPagePool::Stats ClusterPagePool::stats() const {
  std::lock_guard<std::mutex> lk(mutex_);
  Stats st {};
  st.poolCapacityBytes = size_t(poolCapacitySlots_) * ClusterPages::PageSizeBytes;
  st.poolBudgetBytes   = size_t(lru_.maxSlots()) * ClusterPages::PageSizeBytes;
  st.residentPages     = lru_.residentCount();
  st.rootPages         = lru_.rootResidentCount();
  st.streamingPages    = st.residentPages > st.rootPages ? (st.residentPages - st.rootPages) : 0u;
  st.activePageTasks   = lastTaskCount_;
  st.totalUploads      = totalUploads_;
  st.totalEvictions    = lru_.evictionCount();
  for(const auto& gi : instancesCpu_)
    if((gi.flags & 1u) != 0u)
      ++st.activeInstances;
  return st;
  }

void ClusterPagePool::ensurePoolCapacity(Encoder<CommandBuffer>& cmd, uint32_t neededSlots) {
  const uint32_t clamped = std::min(neededSlots, lru_.maxSlots());
  if(clamped <= poolCapacitySlots_)
    return;
  uint32_t nextSlots = std::max<uint32_t>(512u, poolCapacitySlots_ * 2u); // starts at 32 MiB
  while(nextSlots < clamped)
    nextSlots *= 2u;
  nextSlots = std::min(nextSlots, lru_.maxSlots());

  auto& device = Resources::device();
  auto newPool = device.ssbo(Uninitialized, size_t(nextSlots) * ClusterPages::PageSizeBytes);
  if(poolCapacitySlots_ > 0u && !poolGpu_.isEmpty()) {
    // 2D page-wise copy via clusterPageUpload (X=256, Y=oldSlots <= 32768) stays strictly within
    // DirectX 12's 65,535 compute workgroup limit per dimension.
    std::vector<uint32_t> identitySlots(poolCapacitySlots_);
    for(uint32_t s = 0; s < poolCapacitySlots_; ++s)
      identitySlots[s] = s;
    auto slotBuf = device.ssbo(BufferHeap::Upload, identitySlots.data(), identitySlots.size() * sizeof(uint32_t));
    const uint32_t copyPages = poolCapacitySlots_;
    cmd.setFramebuffer({});
    cmd.setBinding(0, newPool);
    cmd.setBinding(1, poolGpu_);
    cmd.setBinding(2, slotBuf);
    cmd.setPushData(&copyPages, sizeof(copyPages));
    cmd.setPipeline(Shaders::inst().clusterPageUpload);
    cmd.dispatch(ClusterPages::PageSizeWords / 64u, copyPages, 1u);
    Resources::recycle(std::move(slotBuf));
    Resources::recycle(std::move(poolGpu_));
    }
  poolGpu_           = std::move(newPool);
  poolCapacitySlots_ = nextSlots;
  Log::i("[cluster-pool] capacity ", uint64_t(size_t(poolCapacitySlots_) * ClusterPages::PageSizeBytes / (1024 * 1024)),
         " MiB / budget ", uint64_t(poolBudgetMb()), " MiB (", uint64_t(poolCapacitySlots_), " x 64 KiB slots)");
  }

void ClusterPagePool::ioWorkerLoop() {
  for(;;) {
    IoRequest req;
    {
      std::unique_lock<std::mutex> lk(ioMutex_);
      ioCv_.wait(lk, [&] { return ioStop_ || !ioPending_.empty(); });
      if(ioStop_)
        return;
      // Pop highest-priority pending request.
      auto best = std::max_element(ioPending_.begin(), ioPending_.end(),
                                   [](const IoRequest& a, const IoRequest& b) { return a.priority < b.priority; });
      req = std::move(*best);
      ioPending_.erase(best);
    }

    std::vector<uint8_t> pageBuf(ClusterPages::PageSizeBytes, 0u);
    bool ok = false;
    std::ifstream file(req.filePath, std::ios::binary);
    if(file && file.seekg(std::streamoff(req.fileOffset)) &&
       file.read(reinterpret_cast<char*>(pageBuf.data()), std::streamsize(req.byteSize))) {
      std::span<const uint8_t> raw(pageBuf.data(), req.byteSize);
      ok = ClusterPages::validatePageBytes(raw, req.localPageId, req.expectedClusters,
                                           req.expectedPosStep, req.groupCount, req.totalClusters);
      }

    if(ok) {
      std::lock_guard<std::mutex> lk(ioMutex_);
      CompletedPage cp;
      cp.globalPageId = req.globalPageId;
      cp.isRoot       = false;
      cp.bytes        = std::move(pageBuf);
      ioCompleted_.push_back(std::move(cp));
      } else {
      std::lock_guard<std::mutex> lk(mutex_);
      if(req.globalPageId < pageInFlight_.size())
        pageInFlight_[req.globalPageId] = 0u;
      }
    }
  }

const ClusterPagePool::AssetRecord* ClusterPagePool::findAssetForGlobal(uint32_t gid, uint32_t& outLocal) const {
  if(EncodeBatchOpt::isBatchEnabled()) {
    const auto it = std::upper_bound(assetPageRanges_.begin(), assetPageRanges_.end(), gid,
                                     [](uint32_t val, const AssetPageRange& r) { return val < r.globalEnd; });
    if(it == assetPageRanges_.end())
      return nullptr;
    const auto& a = assets_[it->assetId];
    if(!a.alive || gid < a.pageTableOffset)
      return nullptr;
    outLocal = gid - a.pageTableOffset;
    return &a;
    }
  for(const auto& a : assets_) {
    if(!a.alive) continue;
    if(gid >= a.pageTableOffset && gid < a.pageTableOffset + a.pageCount) {
      outLocal = gid - a.pageTableOffset;
      return &a;
      }
    }
  return nullptr;
  }

size_t ClusterPagePool::groupActiveInstances(bool withLeafStats) {
  size_t activeGroups = 0u;
  const void* lastTag = nullptr;
  uint32_t lastGroupIdx = ClusterPages::InvalidIndex;
  scratchOwnerLookup_.clear();

  auto getGroupIdx = [&](const void* tag) -> uint32_t {
    if(lastGroupIdx != ClusterPages::InvalidIndex && tag == lastTag)
      return lastGroupIdx;
    if(activeGroups <= 8u) {
      for(size_t i = 0u; i < activeGroups; ++i) {
        if(scratchOwnerGroups_[i].tag == tag) {
          lastTag = tag;
          lastGroupIdx = uint32_t(i);
          return lastGroupIdx;
          }
        }
      } else {
      if(const auto it = scratchOwnerLookup_.find(tag); it != scratchOwnerLookup_.end()) {
        lastTag = tag;
        lastGroupIdx = it->second;
        return lastGroupIdx;
        }
      }
    const uint32_t idx = uint32_t(activeGroups++);
    if(activeGroups > scratchOwnerGroups_.size())
      scratchOwnerGroups_.resize(activeGroups);
    auto& g = scratchOwnerGroups_[idx];
    g.tag           = tag;
    g.totalLeaves   = 0u;
    g.maxInstLeaves = 0u;
    g.instIds.clear();
    if(activeGroups > 8u) {
      if(scratchOwnerLookup_.empty()) {
        for(uint32_t j = 0u; j < idx; ++j)
          scratchOwnerLookup_.emplace(scratchOwnerGroups_[j].tag, j);
        }
      scratchOwnerLookup_.emplace(tag, idx);
      }
    lastTag = tag;
    lastGroupIdx = idx;
    return idx;
    };

  for(uint32_t instIdx = 0u; instIdx < instancesCpu_.size(); ++instIdx) {
    const auto& gi = instancesCpu_[instIdx];
    if((gi.flags & 1u) == 0u || gi.assetId >= assets_.size() || !assets_[gi.assetId].alive)
      continue;
    const void* tag = instIdx < instanceOwners_.size() ? instanceOwners_[instIdx] : nullptr;
    auto& g = scratchOwnerGroups_[getGroupIdx(tag)];
    g.instIds.push_back(instIdx);
    if(withLeafStats) {
      const uint32_t lc = assets_[gi.assetId].bvhLeafCount;
      g.totalLeaves += lc;
      g.maxInstLeaves = std::max(g.maxInstLeaves, lc);
      }
    }
  return activeGroups;
  }

void ClusterPagePool::prepareFrame(Encoder<CommandBuffer>& cmd, uint8_t fId) {
  std::lock_guard<std::mutex> lk(mutex_);
  visQueueReady_ = false;
  if(pageTableCpu_.empty())
    return;
  if(GlobalsOpt::isProfileMarkersEnabled())
    cmd.setDebugMarker("Globals-clusterpool");
  ++frameIndex_;
  const uint32_t totalGlobalPages = uint32_t(pageTableCpu_.size());

  // 1. Read back GPU feedback from FramesInFlight frames ago (zero GPU stall!).
  const uint32_t fi = fId % FramesInFlight;
  if(feedbackWritten_[fi] && !feedbackRead_[fi].isEmpty() && feedbackReadWords_[fi] > 0u) {
    feedbackWritten_[fi] = false;
    const uint32_t readCount = std::min(totalGlobalPages, feedbackReadWords_[fi]);
    if(readCount > 0u) {
      feedbackScratch_.resize(readCount);
      Resources::device().readBytes(feedbackRead_[fi], feedbackScratch_.data(), size_t(readCount) * sizeof(uint32_t));

      scratchRequests_.clear();
      auto processFeedbackWord = [&](uint32_t gid, uint32_t word) {
        if((word & 0x80000000u) != 0u)
          lru_.touch(gid, frameIndex_);
        const uint32_t prio = word & 0x7FFFFFFFu;
        if(prio > 0u && !lru_.isResident(gid))
          scratchRequests_.emplace_back(prio, gid);
        };
      uint32_t gid = 0u;
      if(EncodeBatchOpt::isBatchEnabled()) {
        for(; gid + 1u < readCount; gid += 2u) {
          uint64_t w64 = 0u;
          std::memcpy(&w64, &feedbackScratch_[gid], sizeof(w64));
          if(w64 == 0u)
            continue;
          if(feedbackScratch_[gid] != 0u)
            processFeedbackWord(gid, feedbackScratch_[gid]);
          if(feedbackScratch_[gid + 1u] != 0u)
            processFeedbackWord(gid + 1u, feedbackScratch_[gid + 1u]);
          }
        }
      for(; gid < readCount; ++gid) {
        const uint32_t word = feedbackScratch_[gid];
        if(word != 0u)
          processFeedbackWord(gid, word);
        }

      if(!scratchRequests_.empty()) {
        std::sort(scratchRequests_.begin(), scratchRequests_.end(),
                  [](const auto& a, const auto& b) { return a.first > b.first; });

        scratchToQueue_.clear();
        auto enqueueOne = [&](uint32_t reqGid, uint32_t prio) {
          if(scratchToQueue_.size() >= 128u || reqGid >= pageInFlight_.size())
            return;
          if(lru_.isResident(reqGid) || pageInFlight_[reqGid] != 0u)
            return;
          uint32_t localPid = 0;
          const AssetRecord* a = findAssetForGlobal(reqGid, localPid);
          if(!a || localPid < a->rootPageCount || a->filePath.empty())
            return;
          const auto& ph = a->pages[localPid];
          pageInFlight_[reqGid] = 1u;
          IoRequest r;
          r.globalPageId     = reqGid;
          r.localPageId      = localPid;
          r.priority         = prio;
          r.filePath         = a->filePath;
          r.fileOffset       = a->pageBlobFileOffset + ph.blobOffset;
          r.byteSize         = ph.byteSize;
          r.expectedClusters = ph.clusterCount;
          r.expectedPosStep  = a->positionStep;
          r.groupCount       = a->groupCount;
          r.totalClusters    = a->clusterCount;
          scratchToQueue_.push_back(std::move(r));
          };

        // Recursively queue the full transitive ancestor closure (oldest ancestors first)
        // so DAG prefix dependencies from off-screen sibling branches never deadlock deferred completions.
        auto enqueueWithDeps = [&](auto& self, uint32_t reqGid, uint32_t prio, uint32_t depth) -> void {
          if(depth > 64u || scratchToQueue_.size() >= 128u || reqGid >= pageInFlight_.size())
            return;
          if(lru_.isResident(reqGid))
            return;
          if(reqGid < lru_.pages().size()) {
            for(uint32_t dep : lru_.pages()[reqGid].deps)
              self(self, dep, std::min<uint32_t>(0x7FFFFFFFu, prio + 1024u), depth + 1u);
            }
          enqueueOne(reqGid, prio);
          };

        for(const auto& [prio, reqGid] : scratchRequests_) {
          if(scratchToQueue_.size() >= 128u)
            break;
          enqueueWithDeps(enqueueWithDeps, reqGid, prio, 0u);
          }

        if(!scratchToQueue_.empty()) {
          std::lock_guard<std::mutex> ioLk(ioMutex_);
          if(ioPending_.size() < 512u) {
            for(auto& r : scratchToQueue_)
              ioPending_.push_back(std::move(r));
            ioCv_.notify_one();
            } else {
            for(const auto& r : scratchToQueue_)
              pageInFlight_[r.globalPageId] = 0u;
            }
          }
        scratchToQueue_.clear();
        }
      }
    }

  // 2. Drain completed pages (all Root pages immediately; up to 32 Streaming pages/frame -> 0 spikes).
  scratchReady_.clear();
  {
    std::lock_guard<std::mutex> ioLk(ioMutex_);
    if(!ioCompleted_.empty())
      scratchReady_.swap(ioCompleted_);
  }

  constexpr uint32_t MaxStreamingUploadsPerFrame = 32u;
  uint32_t streamingUploaded = 0u;
  scratchUploadBytes_.clear();
  scratchUploadSlots_.clear();
  scratchDeferred_.clear();

  // Sort so Root pages and pages with already-resident deps install first.
  std::stable_sort(scratchReady_.begin(), scratchReady_.end(), [](const CompletedPage& a, const CompletedPage& b) {
    if(a.isRoot != b.isRoot) return a.isRoot > b.isRoot;
    return a.globalPageId < b.globalPageId;
    });

  for(auto& cp : scratchReady_) {
    if(cp.globalPageId >= pageTableCpu_.size())
      continue;
    if(!cp.isRoot && streamingUploaded >= MaxStreamingUploadsPerFrame) {
      scratchDeferred_.push_back(std::move(cp));
      continue;
      }
    if(!lru_.depsResident(cp.globalPageId)) {
      scratchDeferred_.push_back(std::move(cp));
      continue;
      }
    uint32_t evictedGid = ClusterPages::InvalidIndex;
    const uint32_t slot = lru_.install(cp.globalPageId, frameIndex_, &evictedGid);
    if(slot == ClusterPageLru::InvalidSlot) {
      // Pool saturated with pinned/in-flight slots: retry next frame (0 OOM!).
      scratchDeferred_.push_back(std::move(cp));
      continue;
      }
    if(evictedGid != ClusterPages::InvalidIndex && evictedGid < pageTableCpu_.size())
      pageTableCpu_[evictedGid] = ClusterPages::InvalidIndex;
    pageTableCpu_[cp.globalPageId] = slot;
    if(cp.globalPageId < pageInFlight_.size())
      pageInFlight_[cp.globalPageId] = 0u;
    pageTableDirty_ = true;

    scratchUploadSlots_.push_back(slot);
    scratchUploadBytes_.insert(scratchUploadBytes_.end(), cp.bytes.begin(), cp.bytes.end());
    ++totalUploads_;
    if(!cp.isRoot)
      ++streamingUploaded;
    }

  if(!scratchDeferred_.empty()) {
    std::lock_guard<std::mutex> ioLk(ioMutex_);
    for(auto& cp : scratchDeferred_)
      ioCompleted_.push_back(std::move(cp));
    }
  scratchDeferred_.clear();
  scratchReady_.clear();

  if(!scratchUploadSlots_.empty()) {
    ensurePoolCapacity(cmd, lru_.allocatedSlots());
    auto& device = Resources::device();
    const uint32_t pageCount   = uint32_t(scratchUploadSlots_.size());
    const size_t   bytesNeeded = scratchUploadBytes_.size();
    const size_t   slotsNeeded = scratchUploadSlots_.size() * sizeof(uint32_t);
    if(EncodeBatchOpt::isBatchEnabled()) {
      auto& stagingWords = uploadStaging_[fi];
      auto& stagingSlots = uploadSlotStaging_[fi];
      if(stagingWords.isEmpty() || stagingWords.byteSize() < bytesNeeded) {
        size_t capBytes = std::max<size_t>(ClusterPages::PageSizeBytes * 8u, stagingWords.byteSize() * 2u);
        while(capBytes < bytesNeeded)
          capBytes *= 2u;
        Resources::recycle(std::move(stagingWords));
        stagingWords = device.ssbo(BufferHeap::Upload, Uninitialized, capBytes);
        }
      if(stagingSlots.isEmpty() || stagingSlots.byteSize() < slotsNeeded) {
        size_t capSlots = std::max<size_t>(32u * sizeof(uint32_t), stagingSlots.byteSize() * 2u);
        while(capSlots < slotsNeeded)
          capSlots *= 2u;
        Resources::recycle(std::move(stagingSlots));
        stagingSlots = device.ssbo(BufferHeap::Upload, Uninitialized, capSlots);
        }
      stagingWords.update(scratchUploadBytes_.data(), 0u, bytesNeeded);
      stagingSlots.update(scratchUploadSlots_.data(), 0u, slotsNeeded);
      cmd.setFramebuffer({});
      cmd.setBinding(0, poolGpu_);
      cmd.setBinding(1, stagingWords);
      cmd.setBinding(2, stagingSlots);
      cmd.setPushData(&pageCount, sizeof(pageCount));
      cmd.setPipeline(Shaders::inst().clusterPageUpload);
      cmd.dispatch(ClusterPages::PageSizeWords / 64u, pageCount, 1u);
      } else {
      auto stagingWords = device.ssbo(BufferHeap::Upload, scratchUploadBytes_.data(), bytesNeeded);
      auto stagingSlots = device.ssbo(BufferHeap::Upload, scratchUploadSlots_.data(), slotsNeeded);
      cmd.setFramebuffer({});
      cmd.setBinding(0, poolGpu_);
      cmd.setBinding(1, stagingWords);
      cmd.setBinding(2, stagingSlots);
      cmd.setPushData(&pageCount, sizeof(pageCount));
      cmd.setPipeline(Shaders::inst().clusterPageUpload);
      cmd.dispatch(ClusterPages::PageSizeWords / 64u, pageCount, 1u);
      Resources::recycle(std::move(stagingWords));
      Resources::recycle(std::move(stagingSlots));
      }
    }

  // 3. Upload side tables if dirty & rebuild compact resident-page task list.
  if(pageTableDirty_) {
    cmd.setFramebuffer({});
    uploadBuffer(cmd, pageTableGpu_, pageTableCpu_.data(), pageTableCpu_.size() * sizeof(uint32_t));
    pageTableDirty_ = false;
    pageTasksValid_ = false;
    }
  if(groupChildPageDirty_ && !groupChildPageCpu_.empty()) {
    cmd.setFramebuffer({});
    uploadBuffer(cmd, groupChildPageGpu_, groupChildPageCpu_.data(), groupChildPageCpu_.size() * sizeof(uint32_t));
    groupChildPageDirty_ = false;
    }
  if(bvhNodesDirty_ && !bvhNodesCpu_.empty()) {
    cmd.setFramebuffer({});
    uploadBuffer(cmd, bvhNodesGpu_, bvhNodesCpu_.data(), bvhNodesCpu_.size() * sizeof(ClusterPages::BvhNode));
    bvhNodesDirty_ = false;
    }
  if(instancesDirty_ && !instancesCpu_.empty()) {
    cmd.setFramebuffer({});
    uploadBuffer(cmd, instancesGpu_, instancesCpu_.data(), instancesCpu_.size() * sizeof(GpuInstance));
    instancesDirty_ = false;
    }
  if(matLutDirty_ && !matLutCpu_.empty()) {
    cmd.setFramebuffer({});
    uploadBuffer(cmd, matLutGpu_, matLutCpu_.data(), matLutCpu_.size() * sizeof(MatLutEntry));
    matLutDirty_ = false;
    }

  const bool useBvh = bvhEnabled();
  if(useBvh) {
    // GPU BVH traversal dispatches 1 workgroup per active PagedInstance; rebuild owner-partitioned
    // instance index list ONLY when instances/assets change (zero per-frame task rebuild/upload).
    if(ownerInstDirty_ || (ownerInstIdsGpu_.isEmpty() && !ownerInstIdsCpu_.empty())) {
      ownerInstIdsCpu_.clear();
      ownerInstRanges_.clear();
      const size_t activeGroups = groupActiveInstances(true);
      for(size_t gi = 0u; gi < activeGroups; ++gi) {
        const auto& g = scratchOwnerGroups_[gi];
        const uint32_t first = uint32_t(ownerInstIdsCpu_.size());
        ownerInstIdsCpu_.insert(ownerInstIdsCpu_.end(), g.instIds.begin(), g.instIds.end());
        const uint32_t count = uint32_t(g.instIds.size());
        if(count > 0u)
          ownerInstRanges_[g.tag] = {first, count, g.totalLeaves, g.maxInstLeaves};
        }
      ownerInstDirty_ = false;
      if(!ownerInstIdsCpu_.empty()) {
        cmd.setFramebuffer({});
        uploadBuffer(cmd, ownerInstIdsGpu_, ownerInstIdsCpu_.data(), ownerInstIdsCpu_.size() * sizeof(uint32_t));
        }
      }
    lastTaskCount_ = uint32_t(ownerInstIdsCpu_.size());
    } else if(!pageTasksValid_ || (pageTasksGpu_.isEmpty() && !pageTasksCpu_.empty())) {
    // Legacy Step 1.3 flat page-task fallback (OPENGOTHIC_CLUSTER_BVH=0).
    pageTasksCpu_.clear();
    ownerTaskRanges_.clear();
    const size_t activeGroups = groupActiveInstances(false);
    for(size_t gIdx = 0u; gIdx < activeGroups; ++gIdx) {
      const auto& g = scratchOwnerGroups_[gIdx];
      const uint32_t first = uint32_t(pageTasksCpu_.size());
      for(uint32_t instIdx : g.instIds) {
        const auto& gi = instancesCpu_[instIdx];
        for(uint32_t lp = 0u; lp < gi.pageCount; ++lp) {
          const uint32_t gid  = gi.pageTableOffset + lp;
          const uint32_t slot = pageTableCpu_[gid];
          if(slot != ClusterPages::InvalidIndex)
            pageTasksCpu_.push_back({instIdx, lp, slot, gid});
          }
        }
      const uint32_t count = uint32_t(pageTasksCpu_.size()) - first;
      if(count > 0u)
        ownerTaskRanges_[g.tag] = {first, count};
      }
    lastTaskCount_ = uint32_t(pageTasksCpu_.size());
    pageTasksValid_ = true;
    if(!pageTasksCpu_.empty()) {
      cmd.setFramebuffer({});
      uploadBuffer(cmd, pageTasksGpu_, pageTasksCpu_.data(), pageTasksCpu_.size() * sizeof(PageTask));
      }
    }

  // Clear GPU feedback priority buffer for this frame.
  const auto& shaders = Shaders::inst();
  if(GlobalsOpt::isBatchEnabled() && !shaders.visClear.isEmpty()) {
    const size_t   alignedBytes = GlobalsOpt::alignedClearBytes(totalGlobalPages, sizeof(uint32_t));
    const uint32_t vec4Count    = GlobalsOpt::clearVec4Count(alignedBytes);
    auto&          device       = Resources::device();
    if(pagePriorityGpu_.isEmpty() || pagePriorityGpu_.byteSize() < alignedBytes) {
      Resources::recycle(std::move(pagePriorityGpu_));
      pagePriorityGpu_ = device.ssbo(BufferHeap::Device, Uninitialized, alignedBytes);
      }
    const uint32_t maxGroupsX = std::max<uint32_t>(1u, uint32_t(device.properties().compute.maxGroups.x));
    const uint32_t groups     = std::min((vec4Count + 63u) / 64u, maxGroupsX);
    cmd.setFramebuffer({});
    cmd.setBinding(0, pagePriorityGpu_);
    cmd.setPushData(vec4Count);
    cmd.setPipeline(shaders.visClear);
    cmd.dispatch(groups);
    } else {
    std::vector<uint32_t> zeros(totalGlobalPages, 0u);
    cmd.setFramebuffer({});
    uploadBuffer(cmd, pagePriorityGpu_, zeros.data(), zeros.size() * sizeof(uint32_t));
    }

  if(frameIndex_ == 60u || (frameIndex_ > 60u && (frameIndex_ % 300u) == 0u)) {
    Log::i("[cluster-pool] frame ", frameIndex_, " (", useBvh ? "bvh" : "flat", "): cap=",
           uint64_t(size_t(poolCapacitySlots_) * ClusterPages::PageSizeBytes / (1024u * 1024u)),
           "/", uint64_t(poolBudgetMb()), " MiB, resident=", uint64_t(lru_.residentCount()),
           " (root=", uint64_t(lru_.rootResidentCount()), "), uploads=", totalUploads_,
           ", evictions=", lru_.evictionCount(), ", tasks=", uint64_t(lastTaskCount_));
    }
  }

void ClusterPagePool::updateTreePoses(Encoder<CommandBuffer>& cmd,
                                      const SceneGlobals& scene,
                                      const StorageBuffer& instanceSsbo) {
  std::lock_guard<std::mutex> lk(mutex_);
  if(rigJobsCpu_.empty() || rigBonesCpu_.empty() || Shaders::inst().treePose.isEmpty())
    return;

  uint32_t activeBoneDemand = 0u;
  for(const auto& job : rigJobsCpu_)
    if((job.boneCountAndActive & 0x10000u) != 0u)
      activeBoneDemand += (job.boneCountAndActive & 0xFFFFu);

  if(activeBoneDemand == 0u && !rigJobsDirty_ && !rigInstMapDirty_ && !treePoseMetaGpu_.isEmpty())
    return;

  cmd.setDebugMarker("ClusterTreePose");
  cmd.setFramebuffer({});
  if(rigBonesDirty_ || rigBonesGpu_.isEmpty()) {
    uploadBuffer(cmd, rigBonesGpu_, rigBonesCpu_.data(), rigBonesCpu_.size() * sizeof(ClusterPages::TreeBone));
    rigBonesDirty_ = false;
    }
  if(rigJobsDirty_ || rigJobsGpu_.isEmpty()) {
    uploadBuffer(cmd, rigJobsGpu_, rigJobsCpu_.data(), rigJobsCpu_.size() * sizeof(TreeRigJob));
    rigJobsDirty_ = false;
    }
  if((rigInstMapDirty_ || rigInstMapGpu_.isEmpty()) && !rigInstMapCpu_.empty()) {
    uploadBuffer(cmd, rigInstMapGpu_, rigInstMapCpu_.data(), rigInstMapCpu_.size() * sizeof(uint32_t));
    rigInstMapDirty_ = false;
    }

  auto& device = Resources::device();
  if(treePoseAllocGpu_.isEmpty()) {
    const uint32_t zero[2] = {0u, 0u};
    treePoseAllocZeroGpu_ = device.ssbo(zero, sizeof(zero));
    treePoseAllocGpu_     = device.ssbo(BufferHeap::Device, Uninitialized, sizeof(zero));
    }
  const size_t metaBytes = rigJobsCpu_.size() * 16u;
  if(treePoseMetaGpu_.byteSize() < metaBytes) {
    Resources::recycle(std::move(treePoseMetaGpu_));
    treePoseMetaGpu_ = device.ssbo(BufferHeap::Device, Uninitialized, std::max<size_t>(metaBytes, 64u));
    }
  const uint32_t targetBones = std::clamp<uint32_t>(activeBoneDemand * 2u, 4096u, 1572864u);
  if(treePoseCapacityBones_ < targetBones || treePosesGpu_.isEmpty()) {
    uint32_t cap = std::max<uint32_t>(4096u, treePoseCapacityBones_ * 2u);
    while(cap < targetBones)
      cap = std::min<uint32_t>(cap * 2u, 1572864u);
    Resources::recycle(std::move(treePosesGpu_));
    treePosesGpu_          = device.ssbo(BufferHeap::Device, Uninitialized, size_t(cap) * 48u);
    treePoseCapacityBones_ = cap;
    }

  cmd.setBinding(0, treePoseAllocGpu_);
  cmd.setBinding(1, treePoseAllocZeroGpu_);
  cmd.setPipeline(Shaders::inst().copyBuf);
  cmd.dispatchThreads(2u);

  const uint32_t totalJobs  = uint32_t(rigJobsCpu_.size());
  const uint32_t maxGroupsX = std::max<uint32_t>(1u, uint32_t(device.properties().compute.maxGroups.x));
  struct PosePush {
    uint32_t jobCount;
    uint32_t maxPoseBones;
    uint32_t jobOffset;
    uint32_t pad0;
    };
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, instanceSsbo);
  cmd.setBinding(2, rigBonesGpu_);
  cmd.setBinding(3, rigJobsGpu_);
  cmd.setBinding(4, treePoseMetaGpu_);
  cmd.setBinding(5, treePosesGpu_);
  cmd.setBinding(6, treePoseAllocGpu_);
  cmd.setPipeline(Shaders::inst().treePose);
  for(uint32_t off = 0u; off < totalJobs; off += maxGroupsX) {
    const uint32_t chunk = std::min(maxGroupsX, totalJobs - off);
    const PosePush push  = {chunk, treePoseCapacityBones_, off, 0u};
    cmd.setPushData(push);
    cmd.dispatch(chunk, 1u, 1u);
    }
  }

void ClusterPagePool::cullView(const void* ownerTag,
                               Encoder<CommandBuffer>& cmd,
                               const SceneGlobals& scene,
                               SceneGlobals::VisCamera viewId,
                               const StorageBuffer& visClusters,
                               const StorageBuffer& indirectCmd,
                               const StorageBuffer& cmdCaps,
                               const StorageBuffer& instanceSsbo,
                               const StorageBuffer& bucketSsbo,
                               const Texture2d* hiZ,
                               bool withHiZ,
                               bool emitFeedback,
                               float lodPx,
                               float lodProjection,
                               float lodHeight,
                               const Vec4& lodCamera,
                               const Vec4& lodForwardAndGuard,
                               uint32_t lodDebug,
                               bool ordered,
                               bool visBufferActive,
                               float visSwThresholdPx,
                               bool skipVisEligible,
                               bool visOnly,
                               const Texture2d* prevHiZ,
                               uint32_t hiddenTypes) {
  std::lock_guard<std::mutex> lk(mutex_);
  if(poolGpu_.isEmpty() || instancesGpu_.isEmpty())
    return;

  const bool useBvh = bvhEnabled() && !bvhNodesGpu_.isEmpty() && !ownerInstIdsGpu_.isEmpty();
  OwnerTaskRange range {};
  if(useBvh) {
    const auto it = ownerInstRanges_.find(ownerTag);
    if(it == ownerInstRanges_.end() || it->second.count == 0u)
      return;
    range = it->second;
    } else {
    if(pageTasksGpu_.isEmpty())
      return;
    const auto it = ownerTaskRanges_.find(ownerTag);
    if(it == ownerTaskRanges_.end() || it->second.count == 0u)
      return;
    range = it->second;
    }

  const bool routeVis    = visBufferActive && (viewId == SceneGlobals::V_Main) && !skipVisEligible;
  const bool routeSw     = routeVis && (visSwThresholdPx > 0.f);
  const bool routeDisp   = routeVis && Displacement::enabled() && Shaders::options().doMaterialMaps;
  const bool routeVoxels = routeVis && VisBuffer::naniteVoxelsEnabled();
  const bool usePrevHiZ  = routeVis && withHiZ && (hiZ != nullptr) && (prevHiZ != nullptr);
  ensureDummyBuffers();
  if(routeVis) {
    ensureVisBufferQueues();
    cmd.setFramebuffer({});
    cmd.setBinding(0, visDrawIndirectGpu_);
    cmd.setBinding(1, visDrawIndirectZeroGpu_);
    cmd.setPipeline(Shaders::inst().copyBuf);
    cmd.dispatchThreads(56u);
    visQueueReady_ = true;
    }
  const auto& visIndBuf   = routeVis ? visDrawIndirectGpu_ : dummySsbo_;
  const auto& visPayBuf   = routeVis ? visPayloadGpu_      : dummySsbo_;
  const auto& visIdxBuf   = routeVis ? visIndexListsGpu_   : dummySsbo_;
  const auto& visDisocBuf = routeVis ? visDisoccludedGpu_  : dummySsbo_;

  const bool mainOrHiZ     = (viewId == SceneGlobals::V_Main || viewId == SceneGlobals::V_HiZ);
  const bool hideStatic    = ((hiddenTypes >> DrawCommands::Static) & 1u) != 0u;
  const bool hideLandscape = ((hiddenTypes >> DrawCommands::Landscape) & 1u) != 0u;
  const uint32_t flags = (emitFeedback ? 1u : 0u) |
                         ((lodDebug & 1u) << 1u) |
                         ((lodDebug & 2u) << 1u) |
                         (mainOrHiZ ? 8u : 0u) |
                         (ordered ? 16u : 0u) |
                         (routeVis ? 64u : 0u) |
                         (routeSw ? 128u : 0u) |
                         (skipVisEligible ? 256u : 0u) |
                         (visOnly ? 512u : 0u) |
                         (usePrevHiZ ? 1024u : 0u) |
                         (routeDisp ? 2048u : 0u) |
                         (routeVoxels ? 65536u : 0u) |
                         (hideStatic ? 16384u : 0u) |
                         (hideLandscape ? 32768u : 0u);
  const uint32_t maxGroupsX = std::max<uint32_t>(1u, uint32_t(Resources::device().properties().compute.maxGroups.x));
  const auto&    shaders    = Shaders::inst();
  const bool     swAtShadersReady = VisBuffer::uses64BitAtomics()
                                      ? !shaders.visSwRasterAt.isEmpty()
                                      : (!shaders.visSwRasterAt32Depth.isEmpty() && !shaders.visSwRasterAt32Id.isEmpty());
  const float    atSwPx     = (routeSw && swAtShadersReady)
                                ? std::min(visSwThresholdPx, VisBuffer::effectiveAlphaTestSwThresholdPx())
                                : 0.f;

  if(useBvh) {
    const uint32_t targetLeaves = uint32_t(std::min<uint64_t>(std::max<uint64_t>(range.maxLeaves, range.maxInstLeaves), 2097152u));
    ensureBvhScratchBuffers(false, targetLeaves);
    const uint64_t leafCap = uint64_t(bvhLeavesGpu_.byteSize() / 16u);
    struct BvhPush {
      uint32_t instCount;
      float    znear;
      float    lodPx;
      float    lodProjection;
      float    lodHeight;
      uint32_t flags;
      uint32_t instOffset;
      uint32_t pairCap;
      Vec4     lodCamera;
      Vec4     lodForwardAndGuard;
      uint32_t maxGroupsX;
      float    swThresholdPx;
      float    atSwThresholdPx;
      uint32_t pad2;
      } push = {
        range.count,
        scene.znear,
        lodPx,
        lodProjection,
        lodHeight,
        flags,
        range.first,
        0u,
        lodCamera,
        lodForwardAndGuard,
        maxGroupsX,
        routeSw ? visSwThresholdPx : 0.f,
        atSwPx,
        0u,
        };
    static_assert(sizeof(BvhPush) == 80);

    auto runBatch = [&](uint32_t batchFirst, uint32_t batchCount) {
      // Reset indirect dispatch counters in 1 workgroup (<1 us).
      cmd.setFramebuffer({});
      cmd.setBinding(0, bvhIndirectGpu_);
      cmd.setBinding(1, bvhIndirectZeroGpu_);
      cmd.setPipeline(Shaders::inst().copyBuf);
      cmd.dispatchThreads(16u);

      // Pass 1: workgroup-parallel 4-way BVH traversal -> visibleLeaves[] + bvhIndirect[0..3].
      cmd.setBinding(0, scene.uboGlobal[viewId]);
      cmd.setBinding(1, instanceSsbo);
      cmd.setBinding(2, bucketSsbo);
      cmd.setBinding(3, instancesGpu_);
      cmd.setBinding(4, ownerInstIdsGpu_);
      cmd.setBinding(5, pageTableGpu_);
      cmd.setBinding(6, bvhNodesGpu_);
      cmd.setBinding(7, bvhIndirectGpu_);
      cmd.setBinding(8, bvhLeavesGpu_);
      if(withHiZ && hiZ != nullptr)
        cmd.setBinding(9, *hiZ, Sampler::nearest(ClampMode::ClampToEdge));
      cmd.setPipeline((withHiZ && hiZ != nullptr) ? Shaders::inst().clusterBvhTraverseHiZ
                                                  : Shaders::inst().clusterBvhTraverse);
      if(ordered) {
        push.instCount  = batchCount;
        push.instOffset = batchFirst;
        cmd.setPushData(push);
        cmd.dispatch(1u, 1u, 1u);
        } else {
        for(uint32_t off = 0u; off < batchCount; off += maxGroupsX) {
          const uint32_t chunk = std::min(maxGroupsX, batchCount - off);
          push.instCount  = chunk;
          push.instOffset = batchFirst + off;
          cmd.setPushData(push);
          cmd.dispatch(chunk, 1u, 1u);
          }
        }

      // Pass 2: load-balanced leaf cluster evaluation across all GPU SMs via dispatchIndirect.
      push.instCount  = batchCount;
      push.instOffset = batchFirst;
      cmd.setBinding(0,  scene.uboGlobal[viewId]);
      cmd.setBinding(1,  visClusters);
      cmd.setBinding(2,  instanceSsbo);
      cmd.setBinding(3,  bucketSsbo);
      cmd.setBinding(4,  indirectCmd);
      cmd.setBinding(5,  instancesGpu_);
      cmd.setBinding(6,  poolGpu_);
      cmd.setBinding(7,  pageTableGpu_);
      cmd.setBinding(8,  groupChildPageGpu_);
      cmd.setBinding(9,  bvhIndirectGpu_);
      cmd.setBinding(10, bvhLeavesGpu_);
      cmd.setBinding(11, pagePriorityGpu_);
      if(withHiZ && hiZ != nullptr)
        cmd.setBinding(12, *hiZ, Sampler::nearest(ClampMode::ClampToEdge));
      cmd.setBinding(13, cmdCaps);
      cmd.setBinding(14, visIndBuf);
      cmd.setBinding(15, visPayBuf);
      cmd.setBinding(16, visIdxBuf);
      if(usePrevHiZ) {
        cmd.setBinding(17, *prevHiZ, Sampler::nearest(ClampMode::ClampToEdge));
        cmd.setBinding(18, visDisocBuf);
        }
      ensureDummyBuffers();
      cmd.setBinding(19, matLutGpu_.isEmpty() ? dummySsbo_ : matLutGpu_);
      cmd.setPushData(push);
      cmd.setPipeline(usePrevHiZ ? Shaders::inst().clusterBvhEvalHiZ2
                                 : ((withHiZ && hiZ != nullptr) ? Shaders::inst().clusterBvhEvalHiZ
                                                                : Shaders::inst().clusterBvhEval));
      if(ordered)
        cmd.dispatch(1u, 1u, 1u);
      else
        cmd.dispatchIndirect(bvhIndirectGpu_, 0u);
      };

    if(range.maxLeaves <= leafCap) {
      runBatch(range.first, range.count);
      } else {
      // Partition instances into overflow-free batches so visibleLeaves[] can never truncate.
      uint32_t batchStart = range.first;
      uint64_t batchLeaves = 0u;
      const uint32_t rangeEnd = range.first + range.count;
      for(uint32_t i = range.first; i < rangeEnd; ++i) {
        const uint32_t instIdx = ownerInstIdsCpu_[i];
        const uint32_t assetId = instancesCpu_[instIdx].assetId;
        const uint32_t lc = (assetId < assets_.size()) ? assets_[assetId].bvhLeafCount : 0u;
        if(i > batchStart && batchLeaves + lc > leafCap) {
          runBatch(batchStart, i - batchStart);
          batchStart = i;
          batchLeaves = 0u;
          }
        batchLeaves += lc;
        }
      if(batchStart < rangeEnd)
        runBatch(batchStart, rangeEnd - batchStart);
      }
    return;
    }

  struct Push {
    uint32_t taskCount;
    float    znear;
    float    lodPx;
    float    lodProjection;
    float    lodHeight;
    uint32_t flags;
    uint32_t taskOffset;
    uint32_t pairCap;
    Vec4     lodCamera;
    Vec4     lodForwardAndGuard;
    uint32_t maxGroupsX;
    float    swThresholdPx;
    float    atSwThresholdPx;
    uint32_t pad1;
    } push = {
      range.count,
      scene.znear,
      lodPx,
      lodProjection,
      lodHeight,
      flags,
      range.first,
      0u,
      lodCamera,
      lodForwardAndGuard,
      maxGroupsX,
      routeSw ? visSwThresholdPx : 0.f,
      atSwPx,
      0u,
      };
  static_assert(sizeof(Push) == 80);

  cmd.setFramebuffer({});
  cmd.setBinding(0,  scene.uboGlobal[viewId]);
  cmd.setBinding(1,  visClusters);
  cmd.setBinding(2,  instanceSsbo);
  cmd.setBinding(3,  bucketSsbo);
  cmd.setBinding(4,  indirectCmd);
  cmd.setBinding(5,  instancesGpu_);
  cmd.setBinding(6,  pageTasksGpu_);
  cmd.setBinding(7,  poolGpu_);
  cmd.setBinding(8,  pageTableGpu_);
  cmd.setBinding(9,  groupChildPageGpu_);
  cmd.setBinding(10, pagePriorityGpu_);
  if(withHiZ && hiZ != nullptr)
    cmd.setBinding(11, *hiZ, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(12, cmdCaps);
  cmd.setBinding(13, visIndBuf);
  cmd.setBinding(14, visPayBuf);
  cmd.setBinding(15, visIdxBuf);
  if(usePrevHiZ) {
    cmd.setBinding(16, *prevHiZ, Sampler::nearest(ClampMode::ClampToEdge));
    cmd.setBinding(17, visDisocBuf);
    }
  ensureDummyBuffers();
  cmd.setBinding(18, matLutGpu_.isEmpty() ? dummySsbo_ : matLutGpu_);
  cmd.setPipeline(usePrevHiZ ? Shaders::inst().clusterPageCullHiZ2
                             : ((withHiZ && hiZ != nullptr) ? Shaders::inst().clusterPageCullHiZ
                                                            : Shaders::inst().clusterPageCull));
  if(ordered) {
    cmd.setPushData(push);
    cmd.dispatch(1u, 1u, 1u);
    } else {
    for(uint32_t off = 0u; off < range.count; off += maxGroupsX) {
      const uint32_t chunk = std::min(maxGroupsX, range.count - off);
      push.taskCount  = chunk;
      push.taskOffset = range.first + off;
      cmd.setPushData(push);
      cmd.dispatch(chunk, 1u, 1u);
      }
    }
  }

void ClusterPagePool::retestVisDisoccluded(Encoder<CommandBuffer>& cmd,
                                           const SceneGlobals& scene,
                                           const StorageBuffer& visClusters,
                                           const StorageBuffer& indirectCmd,
                                           const StorageBuffer& cmdCaps,
                                           const StorageBuffer& instanceSsbo,
                                           const StorageBuffer& bucketSsbo,
                                           const Texture2d& hiZ,
                                           float visSwThresholdPx) {
  std::lock_guard<std::mutex> lk(mutex_);
  if(!visQueueReady_ || poolGpu_.isEmpty() || instancesGpu_.isEmpty() ||
     visDrawIndirectGpu_.isEmpty() || visDisoccludedGpu_.isEmpty() ||
     Shaders::inst().visHiZRetest.isEmpty())
    return;

  cmd.setDebugMarker("VisBuffer-HiZ-Retest");
  cmd.setFramebuffer({});
  cmd.setBinding(0, visDrawIndirectPass2Gpu_);
  cmd.setBinding(1, visDrawIndirectZeroGpu_);
  cmd.setPipeline(Shaders::inst().copyBuf);
  cmd.dispatchThreads(56u);

  const uint32_t maxGroupsX = std::max<uint32_t>(1u, uint32_t(Resources::device().properties().compute.maxGroups.x));
  const bool routeSw     = (visSwThresholdPx > 0.f);
  const bool routeDisp   = Displacement::enabled() && Shaders::options().doMaterialMaps;
  const bool routeVoxels = VisBuffer::naniteVoxelsEnabled();
  const auto& shaders  = Shaders::inst();
  const bool swAtShadersReady = VisBuffer::uses64BitAtomics()
                                  ? !shaders.visSwRasterAt.isEmpty()
                                  : (!shaders.visSwRasterAt32Depth.isEmpty() && !shaders.visSwRasterAt32Id.isEmpty());
  const float atSwPx = (routeSw && swAtShadersReady)
                         ? std::min(visSwThresholdPx, VisBuffer::effectiveAlphaTestSwThresholdPx())
                         : 0.f;
  struct RetestPush {
    uint32_t instCount;
    float    znear;
    float    lodPx;
    float    lodProjection;
    float    lodHeight;
    uint32_t flags;
    uint32_t instOffset;
    uint32_t pairCap;
    Vec4     lodCamera;
    Vec4     lodForwardAndGuard;
    uint32_t maxGroupsX;
    float    swThresholdPx;
    float    atSwThresholdPx;
    uint32_t pad2;
    } push = {
      0u,
      scene.znear,
      0.f,
      0.f,
      0.f,
      (routeSw ? 128u : 0u) | (routeDisp ? 2048u : 0u) | (routeVoxels ? 65536u : 0u),
      0u,
      0u,
      Vec4(),
      Vec4(),
      maxGroupsX,
      routeSw ? visSwThresholdPx : 0.f,
      atSwPx,
      0u,
      };
  static_assert(sizeof(RetestPush) == 80);

  cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1,  instanceSsbo);
  cmd.setBinding(2,  bucketSsbo);
  cmd.setBinding(3,  instancesGpu_);
  cmd.setBinding(4,  poolGpu_);
  cmd.setBinding(5,  visDrawIndirectGpu_);
  cmd.setBinding(6,  visDrawIndirectPass2Gpu_);
  cmd.setBinding(7,  visPayloadGpu_);
  cmd.setBinding(8,  visIndexListsGpu_);
  cmd.setBinding(9,  visDisoccludedGpu_);
  cmd.setBinding(10, hiZ, Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(11, visClusters);
  cmd.setBinding(12, indirectCmd);
  cmd.setBinding(13, cmdCaps);
  ensureDummyBuffers();
  cmd.setBinding(14, matLutGpu_.isEmpty() ? dummySsbo_ : matLutGpu_);
  cmd.setPushData(push);
  cmd.setPipeline(Shaders::inst().visHiZRetest);
  cmd.dispatchIndirect(visDrawIndirectGpu_, 64u);
  }

uint32_t ClusterPagePool::vsmInstGroupCountLocked(const void* ownerTag) const {
  if(poolGpu_.isEmpty() || instancesGpu_.isEmpty())
    return 0u;
  const uint32_t maxGroupsX = std::max<uint32_t>(1u, uint32_t(Resources::device().properties().compute.maxGroups.x));
  const bool useBvh = bvhEnabled() && !bvhNodesGpu_.isEmpty() && !ownerInstIdsGpu_.isEmpty();
  if(useBvh) {
    const auto it = ownerInstRanges_.find(ownerTag);
    if(it == ownerInstRanges_.end() || it->second.count == 0u)
      return 0u;
    const auto& range = it->second;
    const uint64_t leafCap = std::max<uint64_t>(bvhLeavesGpu_.byteSize() / 16u, 2097152u);
    if(range.count > maxGroupsX || range.maxLeaves > leafCap)
      return 0u;
    return range.count;
    }
  if(pageTasksGpu_.isEmpty())
    return 0u;
  const auto it = ownerTaskRanges_.find(ownerTag);
  if(it == ownerTaskRanges_.end() || it->second.count == 0u)
    return 0u;
  const auto& range = it->second;
  if(range.count > maxGroupsX)
    return 0u;
  return range.count;
  }

uint32_t ClusterPagePool::vsmInstGroupCount(const void* ownerTag) const {
  std::lock_guard<std::mutex> lk(mutex_);
  return vsmInstGroupCountLocked(ownerTag);
  }

void ClusterPagePool::cullVsm(const void* ownerTag,
                              Encoder<CommandBuffer>& cmd,
                              const SceneGlobals& scene,
                              const StorageBuffer& vsmClusters,
                              const StorageBuffer& indirectCmd,
                              const StorageBuffer& instanceSsbo,
                              const StorageBuffer& bucketSsbo,
                              const StorageBuffer& vsmPageList,
                              const StorageBuffer& lights,
                              uint32_t pairCap,
                              bool emit,
                              float lodPx,
                              float lodProjection,
                              float lodHeight,
                              const Vec4& lodCamera,
                              const Vec4& lodForwardAndGuard,
                              uint32_t casterMask,
                              uint32_t hiddenTypes,
                              const StorageBuffer* vsmStaticDirtyInd) {
  std::lock_guard<std::mutex> lk(mutex_);
  if(poolGpu_.isEmpty() || instancesGpu_.isEmpty())
    return;

  ensureDummyBuffers();
  const bool vsmDispOn     = Displacement::enabled() && Shaders::options().doMaterialMaps &&
                             !vsmDispClustersGpu_.isEmpty() && !vsmDispIndGpu_.isEmpty();
  const bool vsmVoxelOn    = VisBuffer::naniteVoxelsEnabled() &&
                             !vsmVoxelClustersGpu_.isEmpty() && !vsmVoxelIndGpu_.isEmpty();
  const bool hideStatic    = ((hiddenTypes >> DrawCommands::Static) & 1u) != 0u;
  const bool hideLandscape = ((hiddenTypes >> DrawCommands::Landscape) & 1u) != 0u;
  const uint32_t baseFlags = (emit ? 1u : 0u) | (vsmDispOn ? 2048u : 0u) | (vsmVoxelOn ? 65536u : 0u) |
                             ((casterMask & 3u) << 12u) |
                             (hideStatic ? 16384u : 0u) | (hideLandscape ? 32768u : 0u);
  const StorageBuffer& dispClBuf  = vsmDispOn  ? vsmDispClustersGpu_  : dummySsbo_;
  const StorageBuffer& dispIndBuf = vsmDispOn  ? vsmDispIndGpu_       : dummySsbo_;
  const StorageBuffer& voxClBuf   = vsmVoxelOn ? vsmVoxelClustersGpu_ : dummySsbo_;
  const StorageBuffer& voxIndBuf  = vsmVoxelOn ? vsmVoxelIndGpu_      : dummySsbo_;

  const bool useBvh = bvhEnabled() && !bvhNodesGpu_.isEmpty() && !ownerInstIdsGpu_.isEmpty();
  OwnerTaskRange range {};
  if(useBvh) {
    const auto it = ownerInstRanges_.find(ownerTag);
    if(it == ownerInstRanges_.end() || it->second.count == 0u)
      return;
    range = it->second;
    } else {
    if(pageTasksGpu_.isEmpty())
      return;
    const auto it = ownerTaskRanges_.find(ownerTag);
    if(it == ownerTaskRanges_.end() || it->second.count == 0u)
      return;
    range = it->second;
    }

  const auto& devProps      = Resources::device().properties();
  const uint32_t maxGroupsX = std::max<uint32_t>(1u, uint32_t(devProps.compute.maxGroups.x));
  const uint32_t maxMeshX   = Shaders::options().doMeshShading
                                ? std::min<uint32_t>(std::max<uint32_t>(1u, uint32_t(devProps.meshlets.maxGroups.x)), 32768u)
                                : 32768u;

  if(useBvh) {
    const uint32_t targetLeaves = uint32_t(std::min<uint64_t>(std::max<uint64_t>(range.maxLeaves, range.maxInstLeaves), 2097152u));
    ensureBvhScratchBuffers(true, targetLeaves, pairCap);
    const uint64_t leafCap = uint64_t(bvhLeavesGpu_.byteSize() / 16u);
    struct BvhPush {
      uint32_t instCount;
      float    znear;
      float    lodPx;
      float    lodProjection;
      float    lodHeight;
      uint32_t flags;
      uint32_t instOffset;
      uint32_t pairCap;
      Vec4     lodCamera;
      Vec4     lodForwardAndGuard;
      uint32_t maxGroupsX;
      uint32_t pad0;
      uint32_t pad1;
      uint32_t pad2;
      } push = {
        range.count,
        scene.znear,
        lodPx,
        lodProjection,
        lodHeight,
        baseFlags,
        range.first,
        pairCap,
        lodCamera,
        lodForwardAndGuard,
        maxGroupsX,
        0u,
        0u,
        maxMeshX,
        };
    static_assert(sizeof(BvhPush) == 80);

    auto runVsmTraverse = [&](uint32_t batchFirst, uint32_t batchCount, bool useIndirect) {
      cmd.setFramebuffer({});
      cmd.setBinding(0, bvhIndirectGpu_);
      cmd.setBinding(1, bvhIndirectZeroGpu_);
      cmd.setPipeline(Shaders::inst().copyBuf);
      cmd.dispatchThreads(16u);

      cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Vsm]);
      cmd.setBinding(1,  instanceSsbo);
      cmd.setBinding(2,  bucketSsbo);
      cmd.setBinding(3,  instancesGpu_);
      cmd.setBinding(4,  ownerInstIdsGpu_);
      cmd.setBinding(5,  pageTableGpu_);
      cmd.setBinding(6,  bvhNodesGpu_);
      cmd.setBinding(7,  bvhIndirectGpu_);
      cmd.setBinding(8,  bvhLeavesGpu_);
      cmd.setBinding(9,  vsmPageList);
      cmd.setBinding(10, lights);
      cmd.setBinding(11, vsmInstSliceGpu_);
      cmd.setBinding(12, vsmInstPagesGpu_);
      cmd.setPipeline(Shaders::inst().clusterBvhTraverseVsm);
      if(useIndirect) {
        push.instCount  = batchCount;
        push.instOffset = batchFirst;
        cmd.setPushData(push);
        cmd.dispatchIndirect(*vsmStaticDirtyInd, VsmCache::CacheDrawPagedIndOffset);
        } else {
        for(uint32_t off = 0u; off < batchCount; off += maxGroupsX) {
          const uint32_t chunk = std::min(maxGroupsX, batchCount - off);
          push.instCount  = chunk;
          push.instOffset = batchFirst + off;
          cmd.setPushData(push);
          cmd.dispatch(chunk, 1u, 1u);
          }
        }
      };

    auto bindVsmEval = [&]() {
      cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Vsm]);
      cmd.setBinding(1,  vsmClusters);
      cmd.setBinding(2,  instanceSsbo);
      cmd.setBinding(3,  bucketSsbo);
      cmd.setBinding(4,  indirectCmd);
      cmd.setBinding(5,  instancesGpu_);
      cmd.setBinding(6,  poolGpu_);
      cmd.setBinding(7,  pageTableGpu_);
      cmd.setBinding(8,  groupChildPageGpu_);
      cmd.setBinding(9,  bvhIndirectGpu_);
      cmd.setBinding(10, bvhLeavesGpu_);
      cmd.setBinding(11, vsmPageList);
      cmd.setBinding(12, lights);
      cmd.setBinding(13, vsmInstSliceGpu_);
      cmd.setBinding(14, vsmInstPagesGpu_);
      cmd.setBinding(15, vsmCutClustersGpu_);
      if(emit) {
        cmd.setBinding(16, dispClBuf);
        cmd.setBinding(17, dispIndBuf);
        cmd.setBinding(19, voxClBuf);
        cmd.setBinding(20, voxIndBuf);
        }
      ensureDummyBuffers();
      cmd.setBinding(18, matLutGpu_.isEmpty() ? dummySsbo_ : matLutGpu_);
      };

    if(range.maxLeaves <= leafCap) {
      cmd.setFramebuffer({});
      if(!emit) {
        runVsmTraverse(range.first, range.count, vsmStaticDirtyInd != nullptr && range.count <= maxGroupsX);
        push.instCount  = range.count;
        push.instOffset = range.first;
        bindVsmEval();
        cmd.setPushData(push);
        cmd.setPipeline(Shaders::inst().clusterBvhEvalVsm);
        cmd.dispatchIndirect(bvhIndirectGpu_, 0u);
        } else {
        // Direct indirect dispatch over compact hitting cut clusters (with automatic overflow fallback to visibleLeaves[]).
        bindVsmEval();
        cmd.setPushData(push);
        cmd.setPipeline(Shaders::inst().clusterBvhEvalVsmEmit);
        cmd.dispatchIndirect(bvhIndirectGpu_, 16u);
        }
      } else {
      // Multi-batch overflow-free path when an owner's possible leaf count exceeds leafCap.
      if(emit)
        push.flags |= 32u; // force direct emission from each batch's visibleLeaves[]
      uint32_t batchStart = range.first;
      uint64_t batchLeaves = 0u;
      const uint32_t rangeEnd = range.first + range.count;
      auto flushVsmBatch = [&](uint32_t bf, uint32_t bc) {
        runVsmTraverse(bf, bc, false);
        push.instCount  = bc;
        push.instOffset = bf;
        bindVsmEval();
        cmd.setPushData(push);
        cmd.setPipeline(emit ? Shaders::inst().clusterBvhEvalVsmEmit : Shaders::inst().clusterBvhEvalVsm);
        cmd.dispatchIndirect(bvhIndirectGpu_, 0u);
        };
      for(uint32_t i = range.first; i < rangeEnd; ++i) {
        const uint32_t instIdx = ownerInstIdsCpu_[i];
        const uint32_t assetId = instancesCpu_[instIdx].assetId;
        const uint32_t lc = (assetId < assets_.size()) ? assets_[assetId].bvhLeafCount : 0u;
        if(i > batchStart && batchLeaves + lc > leafCap) {
          flushVsmBatch(batchStart, i - batchStart);
          batchStart = i;
          batchLeaves = 0u;
          }
        batchLeaves += lc;
        }
      if(batchStart < rangeEnd)
        flushVsmBatch(batchStart, rangeEnd - batchStart);
      }
    return;
    }

  struct Push {
    uint32_t taskCount;
    float    znear;
    float    lodPx;
    float    lodProjection;
    float    lodHeight;
    uint32_t flags;
    uint32_t taskOffset;
    uint32_t pairCap;
    Vec4     lodCamera;
    Vec4     lodForwardAndGuard;
    uint32_t maxGroupsX;
    float    swThresholdPx;
    uint32_t pad0;
    uint32_t pad1;
    } push = {
      range.count,
      scene.znear,
      lodPx,
      lodProjection,
      lodHeight,
      baseFlags,
      range.first,
      pairCap,
      lodCamera,
      lodForwardAndGuard,
      maxGroupsX,
      0.f,
      0u,
      maxMeshX,
      };
  static_assert(sizeof(Push) == 80);

  cmd.setFramebuffer({});
  cmd.setBinding(0,  scene.uboGlobal[SceneGlobals::V_Vsm]);
  cmd.setBinding(1,  vsmClusters);
  cmd.setBinding(2,  instanceSsbo);
  cmd.setBinding(3,  bucketSsbo);
  cmd.setBinding(4,  indirectCmd);
  cmd.setBinding(5,  instancesGpu_);
  cmd.setBinding(6,  pageTasksGpu_);
  cmd.setBinding(7,  poolGpu_);
  cmd.setBinding(8,  pageTableGpu_);
  cmd.setBinding(9,  groupChildPageGpu_);
  cmd.setBinding(10, vsmPageList);
  cmd.setBinding(11, lights);
  cmd.setBinding(12, dispClBuf);
  cmd.setBinding(13, dispIndBuf);
  ensureDummyBuffers();
  cmd.setBinding(14, matLutGpu_.isEmpty() ? dummySsbo_ : matLutGpu_);
  cmd.setBinding(15, voxClBuf);
  cmd.setBinding(16, voxIndBuf);
  cmd.setPipeline(Shaders::inst().clusterPageCullVsm);
  if(vsmStaticDirtyInd != nullptr && range.count <= maxGroupsX) {
    push.taskCount  = range.count;
    push.taskOffset = range.first;
    cmd.setPushData(push);
    cmd.dispatchIndirect(*vsmStaticDirtyInd, VsmCache::CacheDrawPagedIndOffset);
    } else {
    for(uint32_t off = 0u; off < range.count; off += maxGroupsX) {
      const uint32_t chunk = std::min(maxGroupsX, range.count - off);
      push.taskCount  = chunk;
      push.taskOffset = range.first + off;
      cmd.setPushData(push);
      cmd.dispatch(chunk, 1u, 1u);
      }
    }
  }

void ClusterPagePool::recordFeedbackReadback(Encoder<CommandBuffer>& cmd, uint8_t fId) {
  std::lock_guard<std::mutex> lk(mutex_);
  if(pageTableCpu_.empty() || pagePriorityGpu_.isEmpty())
    return;
  const uint32_t fi = fId % FramesInFlight;
  const uint32_t words = uint32_t(pageTableCpu_.size());
  const size_t bytes = size_t(words) * sizeof(uint32_t);
  if(feedbackRead_[fi].byteSize() < bytes) {
    Resources::recycle(std::move(feedbackRead_[fi]));
    feedbackRead_[fi] = Resources::device().ssbo(BufferHeap::Readback, Uninitialized, bytes);
    }
  cmd.setFramebuffer({});
  cmd.setBinding(0, feedbackRead_[fi]);
  cmd.setBinding(1, pagePriorityGpu_);
  cmd.setPipeline(Shaders::inst().copyBuf);
  cmd.dispatchThreads(words);
  feedbackReadWords_[fi] = words;
  feedbackWritten_[fi]   = true;
  }
