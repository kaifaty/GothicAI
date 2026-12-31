#pragma once

#include <Tempest/AbstractGraphicsApi>

#include "gapi/shaderreflection.h"
#include "vulkan_sdk.h"

namespace Tempest {
namespace Detail {

class VDevice;

class VDescriptorArray : public AbstractGraphicsApi::DescArray {
  public:
    VDescriptorArray(VDevice& dev, AbstractGraphicsApi::Texture** tex, size_t cnt, uint32_t mipLevel, const Sampler& smp);
    VDescriptorArray(VDevice& dev, AbstractGraphicsApi::Texture** tex, size_t cnt, uint32_t mipLevel);
    VDescriptorArray(VDevice& dev, AbstractGraphicsApi::Buffer**  buf, size_t cnt);
    ~VDescriptorArray();

    size_t size() const;
    void setTexture(size_t index, AbstractGraphicsApi::Texture* texture) override;
    bool supportsBatchUpdates() const override { return true; }
    std::optional<size_t> update(AbstractGraphicsApi::Texture* const* tex, size_t count, bool initialize) override;
    std::optional<size_t> update(AbstractGraphicsApi::Buffer* const* buf, size_t count, bool initialize) override;
    std::optional<size_t> updateSlots(const uint32_t* slots, AbstractGraphicsApi::Texture* const* tex, size_t count) override;
    std::optional<size_t> updateSlots(const uint32_t* slots, AbstractGraphicsApi::Buffer* const* buf, size_t count) override;
    auto   set() const -> VkDescriptorSet { return dset; }

    NonUniqResId     nonUniqId = NonUniqResId::I_None;

  private:
    void alloc(VkDescriptorSetLayout lay, VDevice& dev, ShaderReflection::Class cls, size_t cnt);
    void populate(VDevice &dev, AbstractGraphicsApi::Texture **tex, size_t cnt, uint32_t mipLevel, const Sampler *smp);
    void populate(VDevice &dev, AbstractGraphicsApi::Buffer  **buf, size_t cnt);
    template<class Resource, class Describe>
    std::optional<size_t> writeSlots(std::vector<DSharedPtr<Resource*>>& retained, const uint32_t* slots,
                                     Resource* const* src, size_t count, VkDescriptorType type, Describe describe);
    template<class Resource>
    std::optional<size_t> retain(std::vector<DSharedPtr<Resource*>>& retained, Resource* const* src);
    std::optional<size_t> writeTextures(const uint32_t* slots, AbstractGraphicsApi::Texture* const* tex, size_t count);
    std::optional<size_t> writeBuffers (const uint32_t* slots, AbstractGraphicsApi::Buffer*  const* buf, size_t count);

    VDevice&         dev;
    size_t           cnt  = 0;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkDescriptorSet  dset = VK_NULL_HANDLE;
    VkSampler        sampler = VK_NULL_HANDLE;
    uint32_t         mipLevel = uint32_t(-1);
    bool             textureArray = false;
    // Retain the payloads of arrays that are updated in place. A recycled
    // address must never look like the previously written resource.
    std::vector<AbstractGraphicsApi::PTexture> textures;
    std::vector<AbstractGraphicsApi::PBuffer>  buffers;
  };

class VDescriptorHeapArray : public AbstractGraphicsApi::DescArray {
  public:
    VDescriptorHeapArray(VDevice& dev, AbstractGraphicsApi::Texture** tex, size_t cnt, uint32_t mipLevel, const Sampler* smp);
    VDescriptorHeapArray(VDevice& dev, AbstractGraphicsApi::Texture** tex, size_t cnt, uint32_t mipLevel);
    VDescriptorHeapArray(VDevice& dev, AbstractGraphicsApi::Buffer**  buf, size_t cnt);
    ~VDescriptorHeapArray();

    void setTexture(size_t index, AbstractGraphicsApi::Texture* texture) override;

    uint32_t handleR()  const { return dPtrR; }
    uint32_t handleS()  const { return dPtrS; }

    NonUniqResId nonUniqId = NonUniqResId::I_None;

  private:
    void     clear();

    VDevice& dev;
    uint32_t dPtrR = 0xFFFFFFFF;
    uint32_t dPtrS = 0xFFFFFFFF;
    uint32_t cnt   = 0;
    uint32_t mipLevel = uint32_t(-1);
    bool     textureArray = false;
  };

}}
