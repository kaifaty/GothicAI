#pragma once

#include <Tempest/Matrix4x4>

#include "asset/modeltypes.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "animation.h"
#include "skeletonprofile.h"

struct SkeletonLookupContract;
namespace SkinRig { struct Rig; }

class Skeleton final {
  public:
    size_t probeCpuBytes() const;

    Skeleton(const asset::ModelHierarchy& src, const Animation* anim, std::string_view name);
    Skeleton(const SkinRig::Rig& rig, const Animation* anim, std::string_view name);

    struct Node final {
      size_t             parent=size_t(-1);
      Tempest::Matrix4x4 tr;
      std::string        name;
      };

    bool                            ordered=true;
    bool                            nodesAffine=true;
    std::vector<Node>               nodes;
    std::vector<size_t>             rootNodes;
    std::vector<Tempest::Matrix4x4> tr;
    Tempest::Vec3                   rootTr={};

    size_t                          BIP01_HEAD = size_t(-1);

    Tempest::Vec3                   bbox[2]   ={};
    Tempest::Vec3                   bboxCol[2]={};

    size_t                          findNode(std::string_view name, size_t def=size_t(-1)) const;
    // Callers that mutate `nodes` after construction should update names via `setNodeName(...)`
    // or call `invalidateNodeIndex()` / `rebuildNodeIndex()` so `findNode()` preserves exact semantics.
    void                            setNodeName(size_t index, std::string name);
    void                            invalidateNodeIndex() noexcept;
    void                            rebuildNodeIndex();
    size_t                          findRole(BoneRole role, size_t def=size_t(-1)) const;
    const SkeletonProfile&          skeletonProfile() const { return profile; }
    size_t                          findRootNode() const;

    std::string_view                rigFingerprint() const { return fingerprint; }
    std::string_view                name() const { return fileName; }
    const Animation::Sequence*      sequence(std::string_view name) const;
    const Animation*                animation() const { return anim; }
    std::string_view                defaultMesh() const;

    float                           colisionHeight() const;

    struct RigCacheSlot final {
      mutable std::atomic<bool>           ready{false};
      mutable std::mutex                  mutex;
      mutable std::shared_ptr<const void> data;
      mutable size_t                      bytes = 0;

      RigCacheSlot() = default;
      RigCacheSlot(const RigCacheSlot&) {}
      RigCacheSlot& operator=(const RigCacheSlot& other) {
        if(this != &other) {
          std::lock_guard<std::mutex> lock(mutex);
          data.reset();
          bytes = 0;
          ready.store(false, std::memory_order_release);
          }
        return *this;
        }
      RigCacheSlot(RigCacheSlot&& other) noexcept {
        std::lock_guard<std::mutex> lock(other.mutex);
        data  = std::move(other.data);
        bytes = other.bytes;
        ready.store(other.ready.load(std::memory_order_relaxed), std::memory_order_relaxed);
        other.bytes = 0;
        other.ready.store(false, std::memory_order_relaxed);
        }
      RigCacheSlot& operator=(RigCacheSlot&& other) noexcept {
        if(this != &other) {
          std::scoped_lock lock(mutex, other.mutex);
          data  = std::move(other.data);
          bytes = other.bytes;
          ready.store(other.ready.load(std::memory_order_relaxed), std::memory_order_relaxed);
          other.bytes = 0;
          other.ready.store(false, std::memory_order_relaxed);
          }
        return *this;
        }

      template<class T, class Fn>
      std::shared_ptr<const T> getOrBuild(Fn&& build) const {
        if(ready.load(std::memory_order_acquire))
          return std::static_pointer_cast<const T>(data);
        std::lock_guard<std::mutex> lock(mutex);
        if(!ready.load(std::memory_order_relaxed)) {
          size_t builtBytes = 0;
          auto   built      = build(builtBytes);
          data  = std::move(built);
          bytes = builtBytes;
          ready.store(true, std::memory_order_release);
          }
        return std::static_pointer_cast<const T>(data);
        }

      size_t cachedBytes() const {
        return ready.load(std::memory_order_acquire) ? bytes : 0;
        }
      };

    struct HitZonesFitKey final {
      uint64_t bodyProtoId = 0;
      uint64_t headProtoId = 0;
      uint64_t renderRigId = 0;

      bool operator==(const HitZonesFitKey&) const noexcept = default;
      };

    struct HitZonesFitCache final {
      static constexpr size_t MaxEntries = 128;

      struct Entry final {
        HitZonesFitKey              key;
        std::shared_ptr<const void> data;
        size_t                      bytes   = 0;
        uint64_t                    lastUse = 0;
        };

      mutable std::mutex          mutex;
      mutable std::vector<Entry>  entries;
      mutable size_t              dataBytes = 0;
      mutable uint64_t            clock     = 0;
      mutable std::atomic<size_t> totalBytes{0};

      HitZonesFitCache() = default;
      HitZonesFitCache(const HitZonesFitCache&) {}
      HitZonesFitCache& operator=(const HitZonesFitCache& other) {
        if(this != &other) {
          std::lock_guard<std::mutex> lock(mutex);
          std::vector<Entry>().swap(entries);
          dataBytes = 0;
          clock     = 0;
          totalBytes.store(0, std::memory_order_release);
          }
        return *this;
        }
      HitZonesFitCache(HitZonesFitCache&& other) noexcept {
        std::lock_guard<std::mutex> lock(other.mutex);
        entries   = std::move(other.entries);
        dataBytes = other.dataBytes;
        clock     = other.clock;
        totalBytes.store(dataBytes + entries.capacity() * sizeof(Entry), std::memory_order_release);
        std::vector<Entry>().swap(other.entries);
        other.dataBytes = 0;
        other.clock     = 0;
        other.totalBytes.store(0, std::memory_order_release);
        }
      HitZonesFitCache& operator=(HitZonesFitCache&& other) noexcept {
        if(this != &other) {
          std::scoped_lock lock(mutex, other.mutex);
          entries   = std::move(other.entries);
          dataBytes = other.dataBytes;
          clock     = other.clock;
          totalBytes.store(dataBytes + entries.capacity() * sizeof(Entry), std::memory_order_release);
          std::vector<Entry>().swap(other.entries);
          other.dataBytes = 0;
          other.clock     = 0;
          other.totalBytes.store(0, std::memory_order_release);
          }
        return *this;
        }

      template<class T, class Fn>
      std::shared_ptr<const T> getOrBuild(const HitZonesFitKey& key, Fn&& build) const {
        std::lock_guard<std::mutex> lock(mutex);
        for(auto& e : entries) {
          if(e.key == key) {
            e.lastUse = ++clock;
            return std::static_pointer_cast<const T>(e.data);
            }
          }
        size_t builtBytes = 0;
        auto   built      = build(builtBytes);
        if(!built)
          builtBytes = 0;
        std::shared_ptr<const void> erased = built;
        Entry next{key, std::move(erased), builtBytes, ++clock};
        if(entries.size() < MaxEntries) {
          entries.push_back(std::move(next));
          dataBytes += builtBytes;
          } else {
          auto victim = std::min_element(entries.begin(), entries.end(),
            [](const Entry& a, const Entry& b) { return a.lastUse < b.lastUse; });
          const size_t evictedBytes = victim->bytes;
          *victim = std::move(next);
          dataBytes = dataBytes - evictedBytes + builtBytes;
          }
        totalBytes.store(dataBytes + entries.capacity() * sizeof(Entry), std::memory_order_release);
        return std::shared_ptr<const T>(std::move(built));
        }

      size_t cachedBytes() const noexcept {
        return totalBytes.load(std::memory_order_acquire);
        }
      };

    struct MotionMatchMapCache final {
      static constexpr size_t MaxEntries = 128;

      struct Entry final {
        uint64_t                    key     = 0;
        std::shared_ptr<const void> data;
        size_t                      bytes   = 0;
        uint64_t                    lastUse = 0;
        };

      mutable std::mutex          mutex;
      mutable std::vector<Entry>  entries;
      mutable size_t              dataBytes = 0;
      mutable uint64_t            clock     = 0;
      mutable std::atomic<size_t> totalBytes{0};

      MotionMatchMapCache() = default;
      MotionMatchMapCache(const MotionMatchMapCache&) {}
      MotionMatchMapCache& operator=(const MotionMatchMapCache& other) {
        if(this != &other) {
          std::lock_guard<std::mutex> lock(mutex);
          std::vector<Entry>().swap(entries);
          dataBytes = 0;
          clock     = 0;
          totalBytes.store(0, std::memory_order_release);
          }
        return *this;
        }
      MotionMatchMapCache(MotionMatchMapCache&& other) noexcept {
        std::lock_guard<std::mutex> lock(other.mutex);
        entries   = std::move(other.entries);
        dataBytes = other.dataBytes;
        clock     = other.clock;
        totalBytes.store(dataBytes + entries.capacity() * sizeof(Entry), std::memory_order_release);
        std::vector<Entry>().swap(other.entries);
        other.dataBytes = 0;
        other.clock     = 0;
        other.totalBytes.store(0, std::memory_order_release);
        }
      MotionMatchMapCache& operator=(MotionMatchMapCache&& other) noexcept {
        if(this != &other) {
          std::scoped_lock lock(mutex, other.mutex);
          entries   = std::move(other.entries);
          dataBytes = other.dataBytes;
          clock     = other.clock;
          totalBytes.store(dataBytes + entries.capacity() * sizeof(Entry), std::memory_order_release);
          std::vector<Entry>().swap(other.entries);
          other.dataBytes = 0;
          other.clock     = 0;
          other.totalBytes.store(0, std::memory_order_release);
          }
        return *this;
        }

      template<class T, class Fn>
      std::shared_ptr<const T> getOrBuild(uint64_t key, Fn&& build) const {
        std::lock_guard<std::mutex> lock(mutex);
        for(auto& e : entries) {
          if(e.key == key) {
            e.lastUse = ++clock;
            return std::static_pointer_cast<const T>(e.data);
            }
          }
        size_t builtBytes = 0;
        auto   built      = build(builtBytes);
        if(!built)
          return nullptr;
        std::shared_ptr<const void> erased = built;
        Entry next{key, std::move(erased), builtBytes, ++clock};
        if(entries.size() < MaxEntries) {
          entries.push_back(std::move(next));
          dataBytes += builtBytes;
          } else {
          auto victim = std::min_element(entries.begin(), entries.end(),
            [](const Entry& a, const Entry& b) { return a.lastUse < b.lastUse; });
          const size_t evictedBytes = victim->bytes;
          *victim = std::move(next);
          dataBytes = dataBytes - evictedBytes + builtBytes;
          }
        totalBytes.store(dataBytes + entries.capacity() * sizeof(Entry), std::memory_order_release);
        return std::shared_ptr<const T>(std::move(built));
        }

      size_t cachedBytes() const noexcept {
        return totalBytes.load(std::memory_order_acquire);
        }
      };

    const RigCacheSlot&             reachRigCache() const { return reachRigSlot; }
    const RigCacheSlot&             footIkRigCache() const { return footIkRigSlot; }
    const RigCacheSlot&             aimWalkRigCache() const { return aimWalkRigSlot; }
    const RigCacheSlot&             bowDrawRigCache() const { return bowDrawRigSlot; }
    const RigCacheSlot&             gazeRigCache() const { return gazeRigSlot; }
    const RigCacheSlot&             flinchRigCache() const { return flinchRigSlot; }
    const RigCacheSlot&             leanRigCache() const { return leanRigSlot; }
    const RigCacheSlot&             aimRigCache() const { return aimRigSlot; }
    const RigCacheSlot&             quiverHandRigCache() const { return quiverHandRigSlot; }
    const RigCacheSlot&             xsomaBindCache() const { return xsomaBindSlot; }
    const RigCacheSlot&             hitZonesCache() const { return hitZonesSlot; }
    const HitZonesFitCache&         hitZonesFitCache() const { return hitZonesFitSlot; }
    const MotionMatchMapCache&      motionMatchMapCache() const { return motionMatchMapSlot; }

    void                            debug() const;

  private:
    friend struct SkeletonLookupContract;
    Skeleton(const asset::ModelHierarchy& src, const Animation* anim, std::string_view name, const SkinRig::Rig* rig);

    struct NameHashSlot final {
      uint32_t hash  = 0;
      uint32_t index = EmptyNode;
      };
    static constexpr uint32_t EmptyNode = uint32_t(-1);

    std::string               fileName, fingerprint;
    const Animation*          anim=nullptr;
    SkeletonProfile           profile;
    std::vector<NameHashSlot> nodeNameIndex;
    size_t                    nodeNameIndexCount = 0;
    uint32_t                  nodeNameMask       = 0;
    bool                      nodeNameIndexValid = false;
    RigCacheSlot     reachRigSlot;
    RigCacheSlot     footIkRigSlot;
    RigCacheSlot     aimWalkRigSlot;
    RigCacheSlot     bowDrawRigSlot;
    RigCacheSlot     gazeRigSlot;
    RigCacheSlot     flinchRigSlot;
    RigCacheSlot     leanRigSlot;
    RigCacheSlot     aimRigSlot;
    RigCacheSlot     quiverHandRigSlot;
    RigCacheSlot     xsomaBindSlot;
    RigCacheSlot        hitZonesSlot;
    HitZonesFitCache    hitZonesFitSlot;
    MotionMatchMapCache motionMatchMapSlot;

    static uint32_t hashBoneName(std::string_view name) noexcept;
    void mkSkeleton();
  };
