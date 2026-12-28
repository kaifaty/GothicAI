#pragma once

#include <Tempest/Texture2d>
#include <array>
#include <atomic>
#include <vector>

#include "utility/spinlock.h"

#include "vulkan_sdk.h"

namespace Tempest {
namespace Detail {

class VDevice;
class VBuffer;
class VTexture;

class VSamplerCache final {
  public:
    VSamplerCache();
    ~VSamplerCache();

    static VkSamplerCreateInfo createInfo(const VDevice& dev, const Sampler& s);

    VkSampler get(const Sampler& s);
    VkSampler get(const Sampler& s, const VTexture* tex);
    uint32_t  getH(const Sampler& s);
    uint32_t  getH(const Sampler& s, const VTexture* tex);
    void      setDevice(VDevice &dev);

  private:
    static constexpr size_t FastCacheSize = 32;
    static uint16_t packKey(const Sampler& s);

    struct Entry {
      Sampler   smp;
      uint64_t  value   = 0;
      };

    uint64_t  implGet(const Sampler& s);
    VkSampler alloc(const Sampler& s);

    mutable SpinLock                      sync;
    std::vector<Entry>                    chunks;
    std::atomic<uint32_t>                 fastCount{0};
    std::array<uint16_t, FastCacheSize>   fastKeys = {};
    std::array<uint64_t, FastCacheSize>   fastVals = {};

    VDevice*           device     = nullptr;
    uint64_t           smpDefault = VK_NULL_HANDLE;
  };

}}
