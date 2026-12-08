#pragma once

#include <array>
#include <atomic>
#include <vector>
#include <mutex>
#include <span>

#include "vulkan_sdk.h"

#include "gapi/shaderreflection.h"
#include "utility/spinlock.h"

namespace Tempest {
namespace Detail {

class VDevice;
class VulkanInstance;
class VDescriptorArray;

class VPoolCache {
  public:
    VPoolCache(VDevice& dev);
    ~VPoolCache();

    struct BindlessLayoutCache {
      static constexpr size_t FastCount = 4;
      struct Entry {
        uint32_t              caps[4] = {};
        uint32_t              nCaps   = 0;
        VkDescriptorSetLayout dLay    = VK_NULL_HANDLE;
        VkPipelineLayout      pLay    = VK_NULL_HANDLE;
        };
      std::atomic<uint32_t>        fastCount{0};
      std::array<Entry, FastCount> fast;
      SpinLock                     sync;
      Entry                        overflow;
      };

    using PushBlock  = ShaderReflection::PushBlock;
    using LayoutDesc = ShaderReflection::LayoutDesc;
    struct Inst {
      VkDescriptorSet       set  = VK_NULL_HANDLE;
      VkDescriptorSetLayout dLay = VK_NULL_HANDLE;
      VkPipelineLayout      pLay = VK_NULL_HANDLE;
      };

    struct SplitInst {
      VkDescriptorSet  sets[2] = {};
      VkPipelineLayout pLay    = VK_NULL_HANDLE;
      };

    void             setupLimits();
    void             notifyDestroy(const AbstractGraphicsApi::NoCopy* res);
    void             notifyUpdate(const VDescriptorArray& arr, uint32_t element);
    struct Range { uint32_t first, count; };
    void             notifyUpdate(const VDescriptorArray& arr, std::span<const Range> ranges);

    VkDescriptorPool allocPool();
    void             freePool(VkDescriptorPool p);

    void             resolveBindlessLayout(const PushBlock &pb, const LayoutDesc& layout, const Bindings& binding,
                                           BindlessLayoutCache* layoutCache,
                                           VkDescriptorSetLayout& outDLay, VkPipelineLayout& outPLay);
    static uint64_t  hashBindless(VkDescriptorSetLayout dLay, const Bindings& binding, uint32_t active);
    Inst             allocBindlessWithLayout(VkDescriptorSetLayout dLay, VkPipelineLayout pLay,
                                             const LayoutDesc& layout, const Bindings& binding);
    Inst             allocBindlessWithLayout(VkDescriptorSetLayout dLay, VkPipelineLayout pLay,
                                             const LayoutDesc& layout, const Bindings& binding, uint64_t hash);
    Inst             allocBindless(const PushBlock &pb, const LayoutDesc& layout, const Bindings& binding,
                                   BindlessLayoutCache* layoutCache = nullptr);
    SplitInst        allocSplit(const PushBlock& pb, const LayoutDesc& layout, const Bindings& binding);

    std::atomic<uint64_t> epoch{1};

  private:
    static constexpr const size_t MaxCache = 2;

    struct DSetKey {
      uint64_t              hash = 0;
      VkDescriptorSetLayout dLay = VK_NULL_HANDLE;
      VkDescriptorSet       set  = VK_NULL_HANDLE;
      };

    struct DSet {
      VkDescriptorSetLayout dLay = VK_NULL_HANDLE;
      Bindings              bindings;
      uint32_t              arrays = 0; // bindings copied from a descriptor array

      VkDescriptorPool      pool = VK_NULL_HANDLE;
      VkDescriptorSet       set  = VK_NULL_HANDLE;
      };

    uint32_t         bindlessCapacity(ShaderReflection::Class cls, size_t size);
    LayoutDesc       bindlessLayout(const LayoutDesc& layout, const Bindings& binding);
    VkDescriptorPool allocPool(const LayoutDesc &l);
    VkDescriptorSet  allocDescSet(VkDescriptorPool pool, VkDescriptorSetLayout lay);
    VkDescriptorSet  cacheSet(std::vector<DSet>& entries, std::vector<DSetKey>& keys,
                              std::vector<uint32_t>& hashTable,
                              VkDescriptorSetLayout setLayout, uint64_t hash,
                              const LayoutDesc& layout, const Bindings& binding);
    void             insertHash(std::vector<uint32_t>& table, const std::vector<DSetKey>& keys, uint32_t idx);
    void             rebuildHash(std::vector<uint32_t>& table, const std::vector<DSetKey>& keys);
    void             initDescriptorSet(VkDescriptorSet dset, const Bindings &binding, const LayoutDesc& l);

    VDevice&                      dev;
    VkPhysicalDeviceLimits        limits = {};
    VkPhysicalDeviceAccelerationStructurePropertiesKHR rtLimits = {};

    std::mutex                    sync;
    std::vector<VkDescriptorPool> cache;
    std::vector<DSet>             descriptors;
    std::vector<DSetKey>          descriptorKeys;
    std::vector<uint32_t>         descriptorHash;
    std::vector<DSet>             splitDescriptors;
    std::vector<DSetKey>          splitDescriptorKeys;
    std::vector<uint32_t>         splitDescriptorHash;
  };

}
}
