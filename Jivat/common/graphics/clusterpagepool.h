#pragma once

#include "graphics/mesh/clusterpages.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <span>
#include <utility>
#include <vector>

// Pure CPU LRU & DAG-prefix residency policy core (testable without GPU / Tempest).
// Guarantees:
//   1. Hard pool slot cap (never exceeds maxSlots).
//   2. Root pages are pinned and never evicted.
//   3. DAG prefix invariant: a page is installed only if all of its dependencies are resident,
//      and a page is evicted only when residentChildCount == 0 (leaf-first LRU).
//   4. Fence safety: a slot is evicted only if lastUsedFrame + fenceLag < currentFrame.
class ClusterPageLru {
  public:
    static constexpr uint32_t InvalidSlot = ClusterPages::InvalidIndex;

    struct PageMeta {
      bool                  active             = false;
      bool                  isRoot             = false;
      bool                  inLru              = false;
      bool                  wasInstalled       = false;
      uint32_t              slot               = InvalidSlot;
      uint32_t              residentChildCount = 0;
      uint32_t              lruPrev            = InvalidSlot;
      uint32_t              lruNext            = InvalidSlot;
      uint64_t              lastUsedFrame      = 0;
      std::vector<uint32_t> deps; // global page IDs that must be resident before this page
      };

    struct SlotMeta {
      uint32_t globalPageId  = InvalidSlot;
      uint64_t lastUsedFrame = 0;
      };

    explicit ClusterPageLru(uint32_t maxSlots = 6144u, uint64_t fenceLag = 3u)
      : maxSlots_(std::max<uint32_t>(1u, maxSlots)), fenceLag_(fenceLag) {}

    void reset(uint32_t maxSlots) {
      maxSlots_ = std::max<uint32_t>(1u, maxSlots);
      pages_.clear();
      freePageIds_.clear();
      slots_.clear();
      freeSlots_.clear();
      lruHead_ = InvalidSlot;
      lruTail_ = InvalidSlot;
      residentCount_ = 0;
      rootResidentCount_ = 0;
      reservedRoots_ = 0;
      evictionCount_ = 0;
      reloadCount_ = 0;
      }

    void resetUploadHistory() {
      reloadCount_ = 0;
      for(auto& page : pages_)
        page.wasInstalled = false;
      }

    uint32_t maxSlots()          const { return maxSlots_; }
    uint32_t allocatedSlots()    const { return uint32_t(slots_.size()); }
    uint32_t residentCount()     const { return residentCount_; }
    uint32_t rootResidentCount() const { return rootResidentCount_; }
    uint32_t reservedRoots()     const { return reservedRoots_; }
    bool     canReserveRoots(uint32_t count) const { return count <= maxSlots_ && reservedRoots_ <= maxSlots_ - count; }
    uint64_t evictionCount()     const { return evictionCount_; }
    uint64_t reloadCount()       const { return reloadCount_; }
    uint32_t pageTableSize()     const { return uint32_t(pages_.size()); }

    uint32_t registerPage(bool isRoot, std::vector<uint32_t> deps) {
      uint32_t id = InvalidSlot;
      if(!freePageIds_.empty()) {
        id = freePageIds_.back();
        freePageIds_.pop_back();
        pages_[id] = PageMeta{};
        } else {
        id = uint32_t(pages_.size());
        pages_.emplace_back();
        }
      auto& pm = pages_[id];
      pm.active = true;
      pm.isRoot = isRoot;
      pm.deps   = std::move(deps);
      if(isRoot)
        ++reservedRoots_;
      return id;
      }

    // Appends a new page ID at the end of the table without recycling freePageIds_.
    // Used by ClusterPagePool where GPU page-table entries for an asset must stay contiguous.
    uint32_t appendPage(bool isRoot, std::vector<uint32_t> deps) {
      const uint32_t id = uint32_t(pages_.size());
      PageMeta pm;
      pm.active = true;
      pm.isRoot = isRoot;
      pm.deps   = std::move(deps);
      pages_.push_back(std::move(pm));
      if(isRoot)
        ++reservedRoots_;
      return id;
      }

    void unregisterPage(uint32_t globalPageId, bool recycleId = true) {
      if(globalPageId >= pages_.size())
        return;
      auto& p = pages_[globalPageId];
      if(!p.active)
        return;
      if(p.isRoot && reservedRoots_ > 0u)
        --reservedRoots_;
      if(p.slot != InvalidSlot) {
        lruUnlink(globalPageId);
        const uint32_t s = p.slot;
        for(uint32_t dep : p.deps) {
          if(dep < pages_.size() && pages_[dep].residentChildCount > 0u) {
            --pages_[dep].residentChildCount;
            if(pages_[dep].residentChildCount == 0u && !pages_[dep].isRoot &&
               pages_[dep].active && pages_[dep].slot != InvalidSlot) {
              lruInsertSorted(dep);
              }
            }
          }
        slots_[s].globalPageId = InvalidSlot;
        freeSlots_.push_back(s);
        p.slot = InvalidSlot;
        if(residentCount_ > 0u) --residentCount_;
        if(p.isRoot && rootResidentCount_ > 0u) --rootResidentCount_;
        }
      p.active             = false;
      p.isRoot             = false;
      p.residentChildCount = 0u;
      p.lastUsedFrame      = 0u;
      p.deps.clear();
      if(recycleId)
        freePageIds_.push_back(globalPageId);
      }

    bool isResident(uint32_t globalPageId) const {
      return globalPageId < pages_.size() && pages_[globalPageId].active && pages_[globalPageId].slot != InvalidSlot;
      }

    uint32_t slotOf(uint32_t globalPageId) const {
      return isResident(globalPageId) ? pages_[globalPageId].slot : InvalidSlot;
      }

    bool depsResident(uint32_t globalPageId) const {
      if(globalPageId >= pages_.size() || !pages_[globalPageId].active)
        return false;
      for(uint32_t dep : pages_[globalPageId].deps)
        if(!isResident(dep))
          return false;
      return true;
      }

    void touch(uint32_t globalPageId, uint64_t frame) {
      if(!isResident(globalPageId))
        return;
      auto& p = pages_[globalPageId];
      if(p.lastUsedFrame >= frame)
        return;
      p.lastUsedFrame = frame;
      slots_[p.slot].lastUsedFrame = frame;
      if(!p.isRoot && p.residentChildCount == 0u)
        lruInsertSorted(globalPageId);
      for(uint32_t dep : p.deps)
        touch(dep, frame);
      }

    // Acquire a slot (from free list, pool growth up to maxSlots_, or fence-safe leaf LRU eviction)
    // and install globalPageId into it. Returns InvalidSlot if deps are not resident or pool is
    // saturated with pinned/in-flight slots.
    uint32_t install(uint32_t globalPageId, uint64_t frame, uint32_t* evictedGlobalPageOut = nullptr) {
      if(evictedGlobalPageOut)
        *evictedGlobalPageOut = InvalidSlot;
      if(globalPageId >= pages_.size() || !pages_[globalPageId].active)
        return InvalidSlot;
      auto& p = pages_[globalPageId];
      if(p.slot != InvalidSlot) {
        touch(globalPageId, frame);
        return p.slot;
        }
      if(!depsResident(globalPageId))
        return InvalidSlot;

      uint32_t slot = InvalidSlot;
      if(!freeSlots_.empty()) {
        slot = freeSlots_.back();
        freeSlots_.pop_back();
        }
      else if(slots_.size() < maxSlots_) {
        slot = uint32_t(slots_.size());
        slots_.push_back({InvalidSlot, 0u});
        }
      else {
        // Leaf-only fence-safe LRU eviction: only non-root resident leaves (residentChildCount == 0)
        // live in the intrusive list, so eviction is O(1) without scanning internal parent nodes.
        uint32_t victimPage = InvalidSlot;
        for(uint32_t gid = lruHead_; gid != InvalidSlot; gid = pages_[gid].lruNext) {
          const auto& cand = pages_[gid];
          if(cand.lastUsedFrame + fenceLag_ >= frame)
            break;
          if(std::find(p.deps.begin(), p.deps.end(), gid) != p.deps.end())
            continue;
          victimPage = gid;
          break;
          }
        if(victimPage == InvalidSlot)
          return InvalidSlot;
        auto& vp = pages_[victimPage];
        const uint32_t victimSlot = vp.slot;
        lruUnlink(victimPage);
        for(uint32_t dep : vp.deps) {
          if(dep < pages_.size() && pages_[dep].residentChildCount > 0u) {
            --pages_[dep].residentChildCount;
            if(pages_[dep].residentChildCount == 0u && !pages_[dep].isRoot &&
               pages_[dep].active && pages_[dep].slot != InvalidSlot) {
              lruInsertSorted(dep);
              }
            }
          }
        vp.slot = InvalidSlot;
        if(residentCount_ > 0u) --residentCount_;
        ++evictionCount_;
        if(evictedGlobalPageOut)
          *evictedGlobalPageOut = victimPage;
        slot = victimSlot;
        }

      if(std::exchange(p.wasInstalled, true))
        ++reloadCount_;
      p.slot = slot;
      p.lastUsedFrame = frame;
      p.residentChildCount = 0u;
      slots_[slot].globalPageId = globalPageId;
      slots_[slot].lastUsedFrame = frame;
      if(!p.isRoot)
        lruInsertSorted(globalPageId);
      for(uint32_t dep : p.deps) {
        auto& dp = pages_[dep];
        if(dp.residentChildCount == 0u && dp.inLru)
          lruUnlink(dep);
        ++dp.residentChildCount;
        }
      ++residentCount_;
      if(p.isRoot)
        ++rootResidentCount_;
      return slot;
      }

    // Verify DAG prefix and leaf-only LRU invariants across all active pages (for contracts/debug).
    bool checkInvariants() const {
      if(slots_.size() > maxSlots_ || residentCount_ > maxSlots_)
        return false;
      std::vector<uint32_t> expectedChildren(pages_.size(), 0u);
      uint32_t countedResident = 0u;
      uint32_t countedRoots    = 0u;
      uint32_t expectedLru     = 0u;
      for(uint32_t gid = 0; gid < pages_.size(); ++gid) {
        const auto& p = pages_[gid];
        if(!p.active || p.slot == InvalidSlot) {
          if(p.inLru)
            return false;
          continue;
          }
        ++countedResident;
        if(p.isRoot)
          ++countedRoots;
        if(p.slot >= slots_.size() || slots_[p.slot].globalPageId != gid)
          return false;
        for(uint32_t dep : p.deps) {
          if(!isResident(dep))
            return false;
          ++expectedChildren[dep];
          }
        }
      if(countedResident != residentCount_ || countedRoots != rootResidentCount_)
        return false;
      for(uint32_t gid = 0; gid < pages_.size(); ++gid) {
        const auto& p = pages_[gid];
        if(!p.active || p.slot == InvalidSlot)
          continue;
        if(p.residentChildCount != expectedChildren[gid])
          return false;
        const bool shouldBeInLru = !p.isRoot && p.residentChildCount == 0u;
        if(p.inLru != shouldBeInLru)
          return false;
        if(shouldBeInLru)
          ++expectedLru;
        }
      uint32_t lruCount = 0u;
      uint64_t prevFrame = 0u;
      for(uint32_t gid = lruHead_; gid != InvalidSlot; gid = pages_[gid].lruNext) {
        if(gid >= pages_.size() || !pages_[gid].active || pages_[gid].isRoot ||
           pages_[gid].slot == InvalidSlot || pages_[gid].residentChildCount != 0u || !pages_[gid].inLru)
          return false;
        if(lruCount > 0u && pages_[gid].lastUsedFrame < prevFrame)
          return false;
        prevFrame = pages_[gid].lastUsedFrame;
        if(++lruCount > maxSlots_)
          return false;
        }
      if(lruCount != expectedLru)
        return false;
      return true;
      }

    const std::vector<PageMeta>& pages() const { return pages_; }

  private:
    void lruUnlink(uint32_t gid) {
      auto& p = pages_[gid];
      if(!p.inLru)
        return;
      if(p.lruPrev != InvalidSlot)
        pages_[p.lruPrev].lruNext = p.lruNext;
      else
        lruHead_ = p.lruNext;
      if(p.lruNext != InvalidSlot)
        pages_[p.lruNext].lruPrev = p.lruPrev;
      else
        lruTail_ = p.lruPrev;
      p.lruPrev = InvalidSlot;
      p.lruNext = InvalidSlot;
      p.inLru   = false;
      }

    void lruInsertSorted(uint32_t gid) {
      lruUnlink(gid);
      auto& p = pages_[gid];
      // Fast path: frames advance monotonically so almost every touch/install appends at tail in O(1).
      uint32_t after = lruTail_;
      while(after != InvalidSlot && pages_[after].lastUsedFrame > p.lastUsedFrame)
        after = pages_[after].lruPrev;
      p.lruPrev = after;
      if(after != InvalidSlot) {
        p.lruNext = pages_[after].lruNext;
        pages_[after].lruNext = gid;
        } else {
        p.lruNext = lruHead_;
        lruHead_ = gid;
        }
      if(p.lruNext != InvalidSlot)
        pages_[p.lruNext].lruPrev = gid;
      else
        lruTail_ = gid;
      p.inLru = true;
      }

    uint32_t              maxSlots_          = 6144u;
    uint64_t              fenceLag_          = 3u;
    std::vector<PageMeta> pages_;
    std::vector<uint32_t> freePageIds_;
    std::vector<SlotMeta> slots_;
    std::vector<uint32_t> freeSlots_;
    uint32_t              lruHead_           = InvalidSlot;
    uint32_t              lruTail_           = InvalidSlot;
    uint32_t              residentCount_     = 0;
    uint32_t              rootResidentCount_ = 0;
    uint32_t              reservedRoots_     = 0;
    uint64_t              evictionCount_     = 0;
    uint64_t              reloadCount_       = 0;
  };

#ifndef CLUSTER_PAGE_POOL_CPU_ONLY

#include <Tempest/CommandBuffer>
#include <Tempest/StorageBuffer>
#include <Tempest/Texture2d>
#include <Tempest/Vec>

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>

#include "graphics/sceneglobals.h"
#include "graphics/clustershoots.h"
#include "meshclusterlod.h"

class VisualObjects;

struct ClusterPageAsset {
  uint32_t              assetId            = ClusterPages::InvalidIndex;
  uint32_t              pageTableOffset    = 0;
  uint32_t              groupOffset        = 0;
  uint32_t              bvhNodeOffset      = 0;
  uint32_t              pageCount          = 0;
  uint32_t              rootPageCount      = 0;
  uint32_t              clusterCount       = 0;
  bool                  hasTreeRig         = false;
  bool                  hasVoxels          = false;
  bool                  offlineWindBounds  = false;
  uint32_t              rigBoneOffset      = 0;
  uint32_t              rigBoneCount       = 0;
  float                 rigHeightCm        = 0.f;
  float                 rigMaxWindTravelCm = 0.f;
  bool                  skinnedCrown       = false;
  uint32_t              crownRadiusCm      = 0;
  uint32_t              shootSlot          = 0;
  std::vector<uint32_t> submeshMaxClusters; // max clusters per submesh material
  ~ClusterPageAsset();
  };

class ClusterPagePool final {
  public:
    static constexpr uint32_t InvalidInstance = ClusterPages::InvalidIndex;
    static constexpr uint32_t FramesInFlight  = 3u;
    using Asset = ClusterPageAsset;

    struct Stats {
      size_t   poolCapacityBytes = 0;
      size_t   poolBudgetBytes   = 0;
      uint32_t residentPages     = 0;
      uint32_t rootPages         = 0;
      uint32_t streamingPages    = 0;
      uint32_t activeInstances   = 0; // in the last prepared frame, like activePageTasks
      uint32_t activePageTasks   = 0;
      uint32_t pendingIoRequests = 0;
      uint64_t totalUploads      = 0;
      uint64_t totalReloads      = 0;
      uint64_t totalEvictions    = 0;
      };

    // Mirrors PagedInstance in cluster_page_cull.comp (48 bytes, std430).
    struct alignas(16) GpuInstance {
      uint32_t assetId         = 0;
      uint32_t instanceId      = ClusterPages::InvalidIndex;
      uint32_t bucketId        = 0;
      uint32_t commandId       = 0;
      uint32_t materialIndex   = ClusterPages::InvalidIndex;
      uint32_t bvhRootNode     = 0;
      uint32_t pageTableOffset = 0;
      uint32_t groupOffset     = 0;
      uint32_t pageCount       = 0;
      uint32_t rootPageCount   = 0;
      uint32_t flags           = 0; // bit0=active, bit1=landscape, bit2=shadowOnly, bit3=visBufferEligible, bit4=dynamic, bit5=offlineWindBounds, bit6=merged, bit7=hasVoxels, bits8..13=shoot slot + 1, bit14=skinned crown, bit15=at rest (GPU only), bits16..22=sector crossfade, bit23=individual sector member
      uint32_t rigPoseRef      = 0; // 0=none, else 1 + rigJobIdx
      };
    static_assert(sizeof(GpuInstance) == 48);

    static bool             enabled();
    static bool             bvhEnabled();
    static bool             treePoseOptEnabled();
    static uint32_t         crownTexelsLog2();   // JIVAT_VSM_CROWN_TEXELS=1, 2, 4 or 8
    static bool             vsmVoxelLodForced(); // JIVAT_VSM_VOXEL_LOD=1
    static uint32_t         windTurns();        // frames to refresh the sun's pages under a swaying crown
    static bool             sunVoxelsSorted();  // sun pages draw the voxels nearest to the light first
#if defined(__APPLE__)
    static constexpr bool   ForestPathOn = false; // the fine pyramid and the near crowns have not been run on Metal
#else
    static constexpr bool   ForestPathOn = true;
#endif
    static bool             nearCrownsCached(); // crowns at rest stay in the sun cache at mips 0 and 1
    static void             setTreePoseOptOverride(std::optional<bool> overrideValue);
    static uint32_t         poolBudgetMb();
    static ClusterPagePool& inst();
    // Decodes ONLY the Root Pages of a .clod v3 metadata into a lightweight proxy ClusterLod::Graph
    // (for RT Proxy BLAS, shadowOnly proxy, and bounding box — zero Streaming Pages decoded).
    // `boxes`: 1 for a submesh that is nothing but closed bodies of voxels for RtProxyBlas::crownRays()
    static ClusterLod::Graph decodeRootProxyGraph(const MeshClusterLod::PagedMetadata& meta,
                                                  size_t submeshCount,
                                                  std::vector<uint32_t>& submeshMaxClustersOut,
                                                  std::vector<uint8_t>* boxes = nullptr);

    ClusterPagePool();
    ~ClusterPagePool();
    ClusterPagePool(const ClusterPagePool&) = delete;
    ClusterPagePool& operator=(const ClusterPagePool&) = delete;

    std::shared_ptr<Asset> registerAsset(MeshClusterLod::PagedMetadata&& meta,
                                         std::vector<uint32_t> submeshMaxClusters);
    std::shared_ptr<Asset> registerLandscapeAsset(ClusterPages::Asset&& asset,
                                                  const std::filesystem::path& filePath,
                                                  uint64_t pageBlobFileOffset);

    uint32_t addInstance(const void* ownerTag, const Asset& asset, uint32_t instanceId, uint32_t bucketId,
                         uint32_t commandId, uint32_t materialIndex, bool isLandscape = false,
                         bool visBufferEligible = false);
    void     updateInstanceBinding(uint32_t pagedInstanceId, uint32_t bucketId, uint32_t commandId);
    void     setCrownFade(uint32_t id, uint8_t amount, bool coarse);
    void     setInstanceActive(uint32_t pagedInstanceId, bool active);
    void     setInstanceShadowOnly(uint32_t pagedInstanceId, bool shadowOnly);
    void     setInstanceVisBuffer(uint32_t pagedInstanceId, bool visBufferEligible);
    void     setInstanceDynamic(uint32_t pagedInstanceId, bool dynamic);
    void     removeInstance(uint32_t pagedInstanceId);

    struct CullBindingsSnapshot {
      const Tempest::StorageBuffer* pool                  = nullptr;
      const Tempest::StorageBuffer* visDrawIndirect       = nullptr;
      const Tempest::StorageBuffer* visDrawIndirectPass2  = nullptr;
      const Tempest::StorageBuffer* visPayload            = nullptr;
      const Tempest::StorageBuffer* visIndexLists         = nullptr;
      const Tempest::StorageBuffer* shootData             = nullptr;
      const Tempest::StorageBuffer* treePoseInstMap       = nullptr;
      const Tempest::StorageBuffer* treePoseMeta          = nullptr;
      const Tempest::StorageBuffer* treePoses             = nullptr;
      const Tempest::StorageBuffer* vsmDispClusters       = nullptr;
      const Tempest::StorageBuffer* vsmDispInd            = nullptr;
      const Tempest::StorageBuffer* vsmVoxelClusters      = nullptr;
      const Tempest::StorageBuffer* vsmVoxelInd           = nullptr;
      const Tempest::StorageBuffer* dummy                 = nullptr;
      uint32_t                      visPayloadCapacity    = 0u;
      uint32_t                      vsmDispCapacity       = 0u;
      uint32_t                      vsmVoxelCapacity      = 0u;
      uint32_t                      vsmInstGroupCount     = 0u;
      bool                          visQueueReady         = false;
      bool                          hasVsmDispQueue       = false;
      bool                          hasVsmVoxelQueue      = false;
      bool                          hasRiggedTrees        = false;
      bool                          hasActiveInstances    = false;
      bool                          hasVisBufferInstances = false;
      };

    CullBindingsSnapshot cullBindingsSnapshot(const void* ownerTag = nullptr,
                                              uint32_t hiddenTypes = 0u) const;

    bool     hasActiveInstances(const void* ownerTag = nullptr) const;
    bool     hasVisBufferInstances(const void* ownerTag = nullptr, uint32_t hiddenTypes = 0u) const;
    uint32_t vsmInstGroupCount(const void* ownerTag) const;
    Stats    stats() const;
    void setTreeBound(uint32_t slot, const Tempest::Vec4& bound);

    const Tempest::StorageBuffer& poolSsbo() const;
    const Tempest::StorageBuffer& bvhNodesSsbo() const;
    const Tempest::StorageBuffer& pageTableSsbo() const;
    const Tempest::StorageBuffer& groupChildPageSsbo() const;
    const Tempest::StorageBuffer& instancesSsbo() const;
    const Tempest::StorageBuffer& visDrawIndirectSsbo() const;
    const Tempest::StorageBuffer& visDrawIndirectPass2Ssbo() const;
    const Tempest::StorageBuffer& visPayloadSsbo() const;
    const Tempest::StorageBuffer& visIndexListsSsbo() const;
    bool                         hasVoxels() const { return voxelAssets_.load(std::memory_order_relaxed)!=0u; }
    bool                         hasShoots() const { return shoots_.active(); }
    bool                         hasShootFields() const { return shoots_.hasFields(); }
    const Tempest::StorageBuffer& shootDataSsbo() const;
    // Null unless a sun pass recorded since dropShootBudget() has decided about contours.
    const Tempest::StorageBuffer* shootBudgetSsbo() const { return shoots_.budget(); }
    void                         dropShootBudget() { shoots_.dropBudget(); }
    const Tempest::StorageBuffer& voxelStatsSsbo() const { return shoots_.voxelStats(); }
    void recordVoxelStats(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId) {
      shoots_.endVoxelStats(cmd,fId,frameIndex_);
      }
    const Tempest::StorageBuffer& treePoseInstMapSsbo() const;
    const Tempest::StorageBuffer& treePoseMetaSsbo() const;
    const Tempest::StorageBuffer& treePosesSsbo() const;
    const Tempest::StorageBuffer& allocatedBones() const { return treePoseAllocGpu_; }
    uint32_t poseLimit() const { return treePoseCapacityBones_ / 2u; }
    bool                          hasRiggedTrees() const;
    uint32_t                      visPayloadCapacity() const { return visPayloadCap_; }
    bool                          visQueueReady() const { return visQueueReady_; }
    const Tempest::StorageBuffer& vsmDispClustersSsbo() const { return vsmDispClustersGpu_; }
    const Tempest::StorageBuffer& vsmDispIndSsbo() const { return vsmDispIndGpu_; }
    uint32_t                      vsmDispCapacity() const { return vsmDispCap_; }
    bool                          hasVsmDispQueue() const { return !vsmDispClustersGpu_.isEmpty() && !vsmDispIndGpu_.isEmpty(); }
    void                          resetVsmDispQueue(Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    const Tempest::StorageBuffer& vsmVoxelClustersSsbo() const { return vsmVoxelClustersGpu_; }
    const Tempest::StorageBuffer& vsmVoxelIndSsbo() const { return vsmVoxelIndGpu_; }
    static constexpr uint32_t     VsmVoxelWords = 28u;
    uint32_t                      vsmVoxelCapacity() const { return vsmVoxelCap_; }
    bool                          hasVsmVoxelQueue() const { return !vsmVoxelClustersGpu_.isEmpty() && !vsmVoxelIndGpu_.isEmpty(); }
    void                          resetVsmVoxelQueue(Tempest::Encoder<Tempest::CommandBuffer>& cmd);

    // Frame lifecycle (called from Renderer / DrawCommands).
    void prepareFrame(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);
    void updateTreePoses(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                         const SceneGlobals& scene,
                         const Tempest::StorageBuffer& instanceSsbo,
                         const Tempest::StorageBuffer& instancePrev, bool continuous);
    void syncCrownShadows(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals& scene,
                          const VisualObjects& owner, const Tempest::StorageBuffer& cacheTags,
                          Tempest::StorageBuffer& history, uint32_t& previousCount, uint32_t frame, bool sectorSwitch);
    void cullView(const void* ownerTag,
                  Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                  const SceneGlobals& scene,
                  SceneGlobals::VisCamera viewId,
                  const Tempest::StorageBuffer& visClusters,
                  const Tempest::StorageBuffer& indirectCmd,
                  const Tempest::StorageBuffer& cmdCaps,
                  const Tempest::StorageBuffer& instanceSsbo,
                  const Tempest::StorageBuffer& bucketSsbo,
                  const Tempest::Texture2d* hiZ,
                  bool withHiZ,
                  bool emitFeedback,
                  float lodPx,
                  float lodProjection,
                  float lodHeight,
                  const Tempest::Vec4& lodCamera,
                  const Tempest::Vec4& lodForwardAndGuard,
                  uint32_t lodDebug,
                  bool ordered = false,
                  bool visBufferActive = false,
                  float visSwThresholdPx = 0.f,
                  bool skipVisEligible = false,
                  bool visOnly = false,
                  const Tempest::Texture2d* prevHiZ = nullptr,
                  uint32_t hiddenTypes = 0u);
    void retestVisDisoccluded(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                              const SceneGlobals& scene,
                              const Tempest::StorageBuffer& visClusters,
                              const Tempest::StorageBuffer& indirectCmd,
                              const Tempest::StorageBuffer& cmdCaps,
                              const Tempest::StorageBuffer& instanceSsbo,
                              const Tempest::StorageBuffer& bucketSsbo,
                              const Tempest::Texture2d& hiZ,
                              float visSwThresholdPx);
    void cullVsm(const void* ownerTag,
                 Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                 const SceneGlobals& scene,
                 const Tempest::StorageBuffer& vsmClusters,
                 const Tempest::StorageBuffer& indirectCmd,
                 const Tempest::StorageBuffer& instanceSsbo,
                 const Tempest::StorageBuffer& bucketSsbo,
                 const Tempest::StorageBuffer& vsmPageList,
                 const Tempest::StorageBuffer& lights,
                 uint32_t pairCap,
                 bool emit,
                 float lodPx,
                 float lodProjection,
                 float lodHeight,
                 const Tempest::Vec4& lodCamera,
                 const Tempest::Vec4& lodForwardAndGuard,
                 uint32_t casterMask = 0u,
                 uint32_t hiddenTypes = 0u,
                 const Tempest::StorageBuffer* vsmStaticDirtyInd = nullptr);
    void recordFeedbackReadback(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);
    void resetDevice();

  private:
    // VisibleLeaf in cluster_bvh_common.glsl. The camera and VSM reuse one scratch buffer.
    static constexpr uint32_t LeafBudget      = 32u * 1024u * 1024u;
    static constexpr uint32_t CameraLeafBytes = 4u * sizeof(uint32_t);
    static constexpr uint32_t VsmLeafBytes    = 3u * sizeof(uint32_t);

    friend struct ClusterPageAsset;
    struct AssetRecord {
      bool                                  alive              = false;
      bool                                  hasVoxels          = false;
      std::filesystem::path                 filePath;
      uint64_t                              pageBlobFileOffset = 0;
      uint64_t                              residencyFrame     = 0;
      uint32_t                              sunSphere          = 0; // radius and signed Y offset in cm, low word first
      float                                 positionStep       = ClusterPages::MinObjectPositionStep;
      uint32_t                              pageTableOffset    = 0;
      uint32_t                              groupOffset        = 0;
      uint32_t                              bvhNodeOffset      = 0;
      uint32_t                              pageCount          = 0;
      uint32_t                              rootPageCount      = 0;
      uint32_t                              clusterCount       = 0;
      uint32_t                              groupCount         = 0;
      uint32_t                              bvhLeafCount       = 0;
      uint32_t                              shootSlot = 0;
      std::vector<ClusterPages::PageHeader> pages;
      std::vector<uint32_t>                 pageDeps;
      };

    struct IoRequest {
      uint32_t globalPageId = 0;
      uint32_t assetId      = 0;
      uint32_t localPageId  = 0;
      uint32_t priority     = 0;
      std::filesystem::path filePath;
      uint64_t fileOffset   = 0;
      uint32_t byteSize     = 0;
      uint32_t expectedClusters = 0;
      float    expectedPosStep  = 0.f;
      uint32_t groupCount       = 0;
      uint32_t totalClusters    = 0;
      };

    struct CompletedPage {
      uint32_t             globalPageId = 0;
      bool                 isRoot       = false;
      std::vector<uint8_t> bytes; // exactly PageSizeBytes (65536), zero-padded
      };

    struct alignas(16) PageTask {
      uint32_t pagedInstIdx = 0;
      uint32_t localPageId  = 0;
      uint32_t poolSlot     = 0;
      uint32_t globalPageId = 0;
      };
    static_assert(sizeof(PageTask) == 16);

    // Mirrors jobs[] in tree_pose.comp (16 bytes, std430).
    struct alignas(16) TreeRigJob {
      uint32_t instanceId         = ClusterPages::InvalidIndex;
      uint32_t boneOffset         = 0;
      uint32_t boneCountAndActive = 0; // lo16=boneCount, bit16=active, hi15=crown radius in cm
      uint32_t heightBits         = 0;
      };
    static_assert(sizeof(TreeRigJob) == 16);

    struct AssetPageRange {
      uint32_t globalEnd = 0; // pageTableOffset + pageCount
      uint32_t assetId   = 0;
      };

    struct ScratchOwnerGroup {
      const void*           tag           = nullptr;
      uint64_t              totalLeaves   = 0;
      uint32_t              maxInstLeaves = 0;
      std::vector<uint32_t> instIds;
      };

    void unregisterAsset(uint32_t assetId);
    AssetRecord* findAssetForGlobal(uint32_t gid, uint32_t& outLocal);
    size_t groupActiveInstances(bool withLeafStats);
    bool hasActiveInstancesLocked(const void* ownerTag) const;
    bool hasVisBufferInstancesLocked(const void* ownerTag, uint32_t hiddenTypes) const;
    uint32_t vsmInstGroupCountLocked(const void* ownerTag) const;
    void ensureDummyBuffers() const;
    void ensureBvhScratchBuffers(bool forVsm, uint32_t minLeaves = 0u, uint32_t minVsmCuts = 0u);
    void ensureVisBufferQueues();
    void ensurePoolCapacity(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint32_t neededSlots);
    void ioWorkerLoop();
    void stopIoWorker();

    mutable std::mutex           mutex_;
    ClusterPageLru               lru_;
    uint64_t                     frameIndex_        = 0;
    uint32_t                     poolCapacitySlots_ = 0;
    uint64_t                     totalUploads_      = 0;
    uint32_t                     lastActiveInstances_ = 0;
    uint32_t                     lastTaskCount_     = 0;

    std::vector<AssetRecord>     assets_;
    std::atomic<uint32_t>        voxelAssets_{0u}; // registered assets with voxel clusters
    std::vector<AssetPageRange>  assetPageRanges_;
    std::vector<uint32_t>        pageTableCpu_;
    std::vector<uint32_t>        groupChildPageCpu_;
    std::vector<ClusterPages::BvhNode> bvhNodesCpu_;
    struct OwnerTaskRange {
      uint32_t first         = 0;
      uint32_t count         = 0;
      uint64_t maxLeaves     = 0;
      uint32_t maxInstLeaves = 0;
      };

    struct alignas(8) MatLutEntry {
      uint32_t bucketId  = ClusterPages::InvalidIndex;
      uint32_t commandId = ClusterPages::InvalidIndex;
      };
    static_assert(sizeof(MatLutEntry) == 8);

    struct ChunkLutGroup {
      uint32_t    gpuInstId   = InvalidInstance;
      uint32_t    lutOffset   = 0u;
      uint32_t    lutCount    = 0u;
      uint32_t    refCount    = 0u;
      uint32_t    activeCount = 0u;
      const void* ownerTag    = nullptr;
      uint32_t    assetId     = ClusterPages::InvalidIndex;
      };

    static constexpr uint32_t MatLutHandleBit = 0x80000000u;

    std::vector<GpuInstance>     instancesCpu_;
    std::vector<const void*>     instanceOwners_;
    // Flags and owners of the last upload: what a frame records asks these, the tick already changes the live ones
    struct RecordedInstance final {
      uint32_t    flags = 0;
      const void* owner = nullptr;
      };
    std::vector<RecordedInstance> recordedInstances_;
    std::vector<uint32_t>        freeInstances_;
    std::vector<MatLutEntry>     matLutCpu_;
    std::vector<MatLutEntry>     matLutSaved_;
    std::vector<uint8_t>         matLutActive_;
    std::unordered_map<uint32_t, ChunkLutGroup> chunkLutByGpuInst_;
    std::map<std::pair<const void*, uint32_t>, uint32_t> chunkLutByOwnerAsset_;
    std::vector<uint8_t>         pageInFlight_;
    std::vector<PageTask>        pageTasksCpu_;
    std::unordered_map<const void*, OwnerTaskRange> ownerTaskRanges_;
    std::vector<uint32_t>        ownerInstIdsCpu_;
    std::unordered_map<const void*, OwnerTaskRange> ownerInstRanges_;
    std::vector<ClusterPages::TreeBone> rigBonesCpu_;
    std::vector<TreeRigJob>      rigJobsCpu_;
    std::vector<uint32_t>        rigJobRefCounts_;
    std::vector<uint32_t>        rigJobActiveCounts_;
    std::vector<uint32_t>        freeRigJobs_;
    std::unordered_map<uint32_t, uint32_t> instToRigJob_;
    std::vector<uint32_t>        rigInstMapCpu_;

    bool                         pageTableDirty_      = false;
    bool                         groupChildPageDirty_ = false;
    bool                         bvhNodesDirty_       = false;
    bool                         instancesDirty_      = false;
    bool                         matLutDirty_         = false;
    bool                         ownerInstDirty_      = false;
    bool                         rigBonesDirty_       = false;
    bool                         rigJobsDirty_        = false;
    bool                         rigInstMapDirty_     = false;
    bool                         pageTasksValid_      = false;
    bool                         visQueueReady_       = false;

    mutable Tempest::StorageBuffer dummySsbo_;
    Tempest::StorageBuffer       poolGpu_;
    Tempest::StorageBuffer       pageTableGpu_;
    Tempest::StorageBuffer       groupChildPageGpu_;
    Tempest::StorageBuffer       bvhNodesGpu_;
    Tempest::StorageBuffer       instancesGpu_;
    Tempest::StorageBuffer       matLutGpu_;
    Tempest::StorageBuffer       pageTasksGpu_;
    Tempest::StorageBuffer       ownerInstIdsGpu_;
    std::vector<Tempest::Vec4>   treeBounds_;
    Tempest::StorageBuffer       treeCellsGpu_;
    uint32_t                     treeCellCount_ = 0;
    bool                         treeCellsDirty_ = true;
    void rebuildTreeCells(Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    struct CrownSlot { uint32_t inst, slot; };
    std::vector<CrownSlot>       crownSlots_;
    const void*                  crownJobsOwner_ = nullptr;
    uint32_t                     crownJobCount_ = 0;
    Tempest::StorageBuffer       crownJobsGpu_;
    ClusterShoots                shoots_;
    Tempest::StorageBuffer       rigBonesGpu_;
    Tempest::StorageBuffer       rigJobsGpu_;
    Tempest::StorageBuffer       rigInstMapGpu_;
    Tempest::StorageBuffer       treePoseMetaGpu_;
    Tempest::StorageBuffer       treePoseTagGpu_;
    Tempest::StorageBuffer       treePosesGpu_;
    Tempest::StorageBuffer       treePoseAllocGpu_;
    Tempest::StorageBuffer       treePoseAllocZeroGpu_;
    uint32_t                     treePoseCapacityBones_ = 0u;
    uint32_t                     treePoseSlot_          = 0u;
    uint32_t                     treePoseEpoch_         = 1u;
    uint32_t                     treePoseLastEpoch_     = 0u;
    bool                         treePosePrevValid_     = false;
    const SceneGlobals*          treePoseLastScene_     = nullptr;
    Tempest::Vec4                treePoseLastWind_;
    Tempest::Vec4                treePoseLastSwing_;
    Tempest::Vec2                treePoseLastFront_;
    Tempest::StorageBuffer       bvhIndirectGpu_;
    Tempest::StorageBuffer       bvhIndirectZeroGpu_;
    Tempest::StorageBuffer       bvhLeavesZeroGpu_;   // its first four words: a new leaf list, the cut stays
    Tempest::StorageBuffer       bvhLeavesGpu_;
    Tempest::StorageBuffer       vsmInstSliceGpu_;
    Tempest::StorageBuffer       vsmInstPagesGpu_;
    Tempest::StorageBuffer       vsmCutClustersGpu_;
    Tempest::StorageBuffer       vsmDispClustersGpu_;
    Tempest::StorageBuffer       vsmDispIndGpu_;
    Tempest::StorageBuffer       vsmDispIndZeroGpu_;
    uint32_t                     vsmDispCap_ = 0u;
    Tempest::StorageBuffer       vsmVoxelClustersGpu_;
    Tempest::StorageBuffer       vsmVoxelIndGpu_;
    Tempest::StorageBuffer       vsmVoxelIndZeroGpu_;
    uint32_t                     vsmVoxelCap_ = 0u;
    Tempest::StorageBuffer       visDrawIndirectGpu_;
    Tempest::StorageBuffer       visDrawIndirectPass2Gpu_;
    Tempest::StorageBuffer       visDrawIndirectZeroGpu_;
    Tempest::StorageBuffer       visPayloadGpu_;
    Tempest::StorageBuffer       visIndexListsGpu_;
    Tempest::StorageBuffer       visDisoccludedGpu_;
    uint32_t                     visPayloadCap_ = 0;
    Tempest::StorageBuffer       pagePriorityGpu_;
    Tempest::StorageBuffer       feedbackRead_[FramesInFlight];
    Tempest::StorageBuffer       uploadStaging_[FramesInFlight];
    Tempest::StorageBuffer       uploadSlotStaging_[FramesInFlight];
    uint32_t                     feedbackReadWords_[FramesInFlight] = {};
    bool                         feedbackWritten_[FramesInFlight]   = {};
    std::vector<uint32_t>        feedbackScratch_;
    std::vector<std::pair<uint32_t, uint32_t>> scratchRequests_;
    std::vector<IoRequest>       scratchToQueue_;
    std::vector<CompletedPage>   scratchReady_;
    std::vector<uint8_t>         scratchUploadBytes_;
    std::vector<uint32_t>        scratchUploadSlots_;
    std::vector<CompletedPage>   scratchDeferred_;
    std::vector<ScratchOwnerGroup> scratchOwnerGroups_;
    std::unordered_map<const void*, uint32_t> scratchOwnerLookup_;

    // Background disk streaming worker.
    mutable std::mutex           ioMutex_;
    std::condition_variable      ioCv_;
    bool                         ioStop_ = false;
    std::vector<IoRequest>       ioPending_;
    std::vector<CompletedPage>   ioCompleted_;
    std::thread                  ioThread_;
  };

#endif
