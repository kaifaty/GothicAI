#pragma once

#include <Tempest/AbstractGraphicsApi>
#include "vulkan_sdk.h"
#include "gapi/deviceallocator.h"

#include <array>
#include <atomic>
#include <mutex>

namespace Tempest {
namespace Detail {

class VDevice;
class VBuffer;
class VTexture;
class VAllocator;

class VTransientHeap;

class VAllocator {
  private:
    struct Provider {
      struct DeviceMemory {
        VkDeviceMemory impl         = VK_NULL_HANDLE;
        uint8_t*       mapped       = nullptr;
        bool           hostCoherent = false;
        bool operator==(const DeviceMemory& other) const noexcept { return impl==other.impl; }
        bool operator!=(const DeviceMemory& other) const noexcept { return impl!=other.impl; }
        };
      ~Provider();

      VDevice*     device=nullptr;

      // Two DeviceAllocator share this provider, each with a lock of its own: the kept page needs one here.
      mutable std::mutex syncLast;
      DeviceMemory lastFree={};
      uint32_t     lastType=0;
      size_t       lastSize=0;
      // what is allocated from each heap, counted always (VDevice::memoryBudget without VK_EXT_memory_budget)
      std::array<std::atomic<uint64_t>,VK_MAX_MEMORY_HEAPS> heapBytes{};
      void         count(uint32_t typeId, size_t size, bool add);
      void         release(DeviceMemory m, size_t size, uint32_t typeId);

      DeviceMemory alloc(size_t size, uint32_t typeId);
      void         free(DeviceMemory m, size_t size, uint32_t typeId);
      // the freed page kept for reuse, as add(typeId, bytes) (DeviceAllocator::unused)
      template<class F>
      void         held(F add) const {
        std::lock_guard<std::mutex> guard(syncLast);
        if(lastFree.impl!=VK_NULL_HANDLE)
          add(lastType,uint64_t(lastSize));
        }
      };

    struct MemRequirements {
      size_t   size;
      size_t   alignment;
      uint32_t memoryTypeBits;
      bool     dedicated;
      bool     dedicatedRq;
      uint32_t pageSize = 0;
      bool     oldestFirst = false;
      };

  public:
    VAllocator();
    ~VAllocator();

    void     setDevice(VDevice& device);
    VDevice* device();

    // Bytes this allocator holds in `heap`, and the heap the last sampled texture was allocated from (-1: none yet).
    uint64_t heapUsage(uint32_t heap) const;
    // Bytes held in each heap but not allocated: free space in the pages and the kept freed page.
    std::array<uint64_t,VK_MAX_MEMORY_HEAPS> heapUnused();
    int32_t  textureHeap() const { return lastTextureHeap.load(std::memory_order_relaxed); }

    using Allocation=typename Tempest::Detail::DeviceAllocator<Provider>::Allocation;

    VBuffer  alloc(const void *mem, size_t size, MemUsage usage, BufferHeap bufHeap);
    VTexture alloc(const Pixmap &pm, uint32_t mip, VkFormat format);
    VTexture alloc(const uint32_t w, const uint32_t h, const uint32_t d, const uint32_t mip, TextureFormat frm, bool imageStore);
    AbstractGraphicsApi::AttachmentMemReq
             attachmentMemReq(TextureFormat frm, uint32_t w, uint32_t h) const;
    AbstractGraphicsApi::PTransientHeap
             allocTransientHeap(size_t byteSize, uint32_t memoryTypeBits);
    VTexture allocAliased(VTransientHeap& heap, size_t offset, uint32_t w, uint32_t h, TextureFormat frm);
    void     freeTransientMemory(VTransientHeap& heap);
    // While on, attachments, storage images and transient heaps share pages that stay here when they become empty
    // (Device::keepImageMemory).
    void     keepImageMemory(bool keep);
    typename Tempest::Detail::DeviceAllocator<Provider>::Usage keptImageMemory() { return kept.usage(); }
    void     free(Allocation& page);
    void     free(VTexture& buf);

    bool     fill  (VBuffer& dest, uint32_t    mem, size_t offset, size_t size);
    bool     update(VBuffer& dest, const void *mem, size_t offset, size_t size);
    bool     read  (VBuffer& src,        void *mem, size_t offset, size_t size);
    void*    mappedData(const VBuffer& buf) const;
    void     flushMapped(VBuffer& buf, size_t offset, size_t size);

    uint8_t* mapDescriptorHeap(VBuffer& heap);
    void     unmapDescriptorHeap(VBuffer& heap);
    void     flushDescriptorHeap(VBuffer& heap);

  private:
    VkDevice                          dev=nullptr;
    Provider                          provider;
    std::atomic<int32_t>              lastTextureHeap{-1};
    Detail::DeviceAllocator<Provider> allocator{provider};
    // Not in heapUnused(): the texture budget cannot use the free space of these pages.
    Detail::DeviceAllocator<Provider> kept{provider};
    std::atomic<bool>                 keepImages{false};

    void getMemoryRequirements   (MemRequirements& out, VkBuffer buf);
    void getImgMemoryRequirements(MemRequirements& out, VkImage  img);
    void alignRange(VkMappedMemoryRange& rgn, size_t nonCoherentAtomSize, size_t &shift);

    Allocation allocMemory(const MemRequirements& rq, const uint32_t heapId, const uint32_t typeId, bool hostVisible);

    bool commit(Provider::DeviceMemory dev, std::mutex& mmapSync, VkBuffer dest, size_t offset, const void *mem, size_t size);
    bool commit(Provider::DeviceMemory dev, std::mutex& mmapSync, VkImage  dest, size_t offset);
  };

class VTransientHeap : public AbstractGraphicsApi::TransientHeap {
  public:
    VTransientHeap(VAllocator& alloc, VkDeviceMemory mem, size_t size, uint32_t typeId);
    VTransientHeap(VAllocator& alloc, const VAllocator::Allocation& page, uint32_t typeId);
    ~VTransientHeap() override;

    size_t   byteSize()      const override { return size; }
    uint32_t memoryTypeBit() const override { return typeId < 32u ? (uint32_t(1u) << typeId) : 0u; }

    VAllocator*            alloc  = nullptr;
    VkDeviceMemory         memory = VK_NULL_HANDLE;
    size_t                 size   = 0;
    uint32_t               typeId = 0;
    VAllocator::Allocation page   = {}; // set: a part of a kept page, `memory` belongs to the page
    std::mutex             bindSync;
  };

}}
