#if defined(TEMPEST_BUILD_VULKAN)

#include "vpoolcache.h"
#include "vdevice.h"
#include "vdescriptorarray.h"

#include <algorithm>
#include <bit>
#include <stdexcept>

using namespace Tempest;
using namespace Tempest::Detail;

static void addPoolSize(VkDescriptorPoolSize *p, size_t &sz, uint32_t cnt, VkDescriptorType elt) {
  for(size_t i=0; i<sz; ++i){
    if(p[i].type==elt) {
      p[i].descriptorCount += cnt;
      return;
      }
    }
  p[sz].type            = elt;
  p[sz].descriptorCount = cnt;
  sz++;
  }

static ShaderReflection::LayoutDesc descriptorPart(ShaderReflection::LayoutDesc layout, uint32_t active) {
  const auto removed = layout.active & ~active;
  layout.active    &= active;
  layout.array     &= active;
  layout.runtime   &= active;
  layout.resources &= active;
  layout.samplers  &= active;
  for(auto mask=removed; mask!=0; mask &= mask-1) {
    const auto i       = std::countr_zero(mask);
    layout.bindings[i] = ShaderReflection::Count;
    layout.stage[i]    = ShaderReflection::None;
    layout.count[i]    = 0;
    layout.bufferSz[i] = 0;
    layout.bufferEl[i] = 0;
    }
  return layout;
  }

static uint64_t hashMix(uint64_t h, uint64_t v) {
  h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
  return h;
  }

static uint64_t hashBindings(VkDescriptorSetLayout dLay, const Bindings& b, uint32_t active) {
  uint64_t h = hashMix(uint64_t(dLay), uint64_t(b.array & active) | (uint64_t(active) << 32));
  for(uint32_t mask=active; mask!=0; mask &= mask-1) {
    const auto i = std::countr_zero(mask);
    h = hashMix(h, reinterpret_cast<uintptr_t>(b.data[i]));
    if((b.array & (1u << i))==0) {
      const auto& s = b.smp[i];
      const auto& m = b.map[i];
      const uint64_t sm = uint64_t(b.offset[i]) |
                          (uint64_t(s.minFilter) << 32) | (uint64_t(s.magFilter) << 35) |
                          (uint64_t(s.mipFilter) << 38) | (uint64_t(s.uClamp) << 41) |
                          (uint64_t(s.vClamp) << 44)    | (uint64_t(s.wClamp) << 47) |
                          (uint64_t(s.anisotropic ? 1u : 0u) << 50) |
                          (uint64_t(m.r) << 51) | (uint64_t(m.g) << 54) |
                          (uint64_t(m.b) << 57) | (uint64_t(m.a) << 60);
      h = hashMix(h, sm);
      }
    }
  return h;
  }

static Bindings activeBindingsCopy(const Bindings& binding, uint32_t active) {
  Bindings key;
  key.array = binding.array & active;
  for(uint32_t mask=active; mask!=0; mask &= mask-1) {
    const auto i  = std::countr_zero(mask);
    key.data[i]   = binding.data[i];
    if((binding.array & (1u << i))==0) {
      key.offset[i] = binding.offset[i];
      key.smp[i]    = binding.smp[i];
      key.map[i]    = binding.map[i];
      }
    }
  return key;
  }

static bool sameActiveBindings(const Bindings& a, const Bindings& b, uint32_t active) {
  if(((a.array ^ b.array) & active)!=0)
    return false;
  for(auto mask=active; mask!=0; mask &= mask-1) {
    const auto i = std::countr_zero(mask);
    if(a.data[i]!=b.data[i])
      return false;
    // An array copies its own descriptors, including their samplers and image views.
    if((a.array & (1u << i))==0 && (a.offset[i]!=b.offset[i] || a.smp[i]!=b.smp[i] || a.map[i]!=b.map[i]))
      return false;
    }
  return true;
  }

VPoolCache::VPoolCache(VDevice& dev)
  : dev(dev) {
  cache.reserve(MaxCache);
  }

VPoolCache::~VPoolCache() {
  for(auto* entries : {&descriptors, &splitDescriptors})
    for(const auto& entry : *entries)
      vkDestroyDescriptorPool(dev.device.impl, entry.pool, nullptr);
  for(auto& i:cache)
    vkDestroyDescriptorPool(dev.device.impl, i, nullptr);
  }

void VPoolCache::setupLimits() {
  if(dev.hasDeviceFeatures2) {
    VkPhysicalDeviceAccelerationStructurePropertiesKHR rtas = {};
    rtas.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR;

    VkPhysicalDeviceProperties2 properties = {};
    properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2_KHR;
    properties.pNext = &rtas;

    auto vkGetPhysicalDeviceProperties2 = PFN_vkGetPhysicalDeviceProperties2(vkGetInstanceProcAddr(dev.instance,"vkGetPhysicalDeviceProperties2KHR"));
    vkGetPhysicalDeviceProperties2(dev.physicalDevice, &properties);

    limits   = properties.properties.limits;
    rtLimits = rtas;
    } else {
    VkPhysicalDeviceProperties prop = {};
    vkGetPhysicalDeviceProperties(dev.physicalDevice, &prop);
    limits = prop.limits;
    }
  }

void VPoolCache::notifyDestroy(const AbstractGraphicsApi::NoCopy* res) {
  std::lock_guard<std::mutex> guard(sync);

  auto eraseFrom = [&](std::vector<DSet>& entries, std::vector<DSetKey>& keys, std::vector<uint32_t>& hashTable) {
    bool erased = false;
    for(size_t i=0; i<entries.size();) {
      auto& d = entries[i];
      if(!d.bindings.contains(res)) {
        ++i;
        continue;
        }
      vkDestroyDescriptorPool(dev.device.impl, d.pool, nullptr);
      d       = std::move(entries.back());
      keys[i] = keys.back();
      entries.pop_back();
      keys.pop_back();
      erased = true;
      }
    if(erased)
      rebuildHash(hashTable, keys);
    return erased;
    };
  const bool erasedDesc  = eraseFrom(descriptors,      descriptorKeys,      descriptorHash);
  const bool erasedSplit = eraseFrom(splitDescriptors, splitDescriptorKeys, splitDescriptorHash);
  if(erasedDesc || erasedSplit)
    epoch.fetch_add(1, std::memory_order_release);
  }

void VPoolCache::notifyUpdate(const VDescriptorArray& arr, uint32_t element) {
  const Range range{element, 1};
  notifyUpdate(arr, std::span(&range,1));
  }

void VPoolCache::notifyUpdate(const VDescriptorArray& arr, std::span<const Range> ranges) {
  // Both forms of cached set hold copies of the array. The caller waits for
  // GPU use of the array and its cached copies before this update.
  std::lock_guard<std::mutex> guard(sync);

  // The source set has already been updated, so copying to cached sets must not allocate.
  VkCopyDescriptorSet cpy[MaxBindings] = {};
  uint32_t cnt = 0;
  for(auto* entries : {&descriptors, &splitDescriptors}) {
    for(const auto& d : *entries) {
      for(uint32_t mask=d.arrays; mask!=0; mask &= mask-1) {
        const auto i = std::countr_zero(mask);
        if(d.bindings.data[i]!=&arr)
          continue;
        for(const auto& range : ranges) {
          VkCopyDescriptorSet& cx = cpy[cnt++];
          cx.sType           = VK_STRUCTURE_TYPE_COPY_DESCRIPTOR_SET;
          cx.srcSet          = arr.set();
          cx.srcArrayElement = range.first;
          cx.dstSet          = d.set;
          cx.dstBinding      = uint32_t(i);
          cx.dstArrayElement = range.first;
          cx.descriptorCount = range.count;
          if(cnt==MaxBindings) {
            vkUpdateDescriptorSets(dev.device.impl, 0, nullptr, cnt, cpy);
            cnt = 0;
            }
          }
        }
      }
    }

  if(cnt>0)
    vkUpdateDescriptorSets(dev.device.impl, 0, nullptr, cnt, cpy);
  }

VkDescriptorPool VPoolCache::allocPool() {
  {
    std::lock_guard<std::mutex> guard(sync);
    if(cache.size()>0) {
      auto ret = cache.back();
      cache.pop_back();
      return ret;
      }
  }

  VkDescriptorPoolSize poolSize[int(ShaderReflection::Class::Count)] = {};
  size_t               pSize   = 0;

  const uint32_t maxResources = 8096;
  const uint32_t maxSamplers  = 1024;

  for(size_t i=0; i<ShaderReflection::Class::Count; ++i) {
    if(i==ShaderReflection::Push)
      continue;
    if(i==ShaderReflection::Tlas && !dev.props.raytracing.rayQuery)
      continue;
    auto& sz = poolSize[pSize];
    ++pSize;

    switch(ShaderReflection::Class(i)) {
      case ShaderReflection::Ubo: {
        sz.type            = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        sz.descriptorCount = std::min(limits.maxDescriptorSetUniformBuffers, maxResources);
        break;
        }
      case ShaderReflection::Texture: {
        sz.type            = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        sz.descriptorCount = std::min(limits.maxDescriptorSetSampledImages, maxResources);
        sz.descriptorCount = std::min(limits.maxDescriptorSetSamplers, sz.descriptorCount);
        sz.descriptorCount = std::min(maxSamplers, sz.descriptorCount);
        break;
        }
      case ShaderReflection::Image: {
        sz.type            = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        sz.descriptorCount = std::min(limits.maxDescriptorSetSampledImages, maxResources);
        break;
        }
      case ShaderReflection::Sampler: {
        sz.type            = VK_DESCRIPTOR_TYPE_SAMPLER;
        sz.descriptorCount = std::min(limits.maxDescriptorSetSamplers, maxSamplers);
        break;
        }
      case ShaderReflection::SsboR:
      case ShaderReflection::SsboRW: {
        sz.type            = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        sz.descriptorCount = std::min(limits.maxDescriptorSetStorageBuffers, maxResources);
        break;
        }
      case ShaderReflection::ImgR:
      case ShaderReflection::ImgRW: {
        sz.type            = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        sz.descriptorCount = std::min(limits.maxDescriptorSetStorageImages, maxResources);
        break;
        }
      case ShaderReflection::Tlas: {
        if(dev.props.raytracing.rayQuery) {
          sz.type            = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
          sz.descriptorCount = std::min(rtLimits.maxDescriptorSetAccelerationStructures, maxSamplers); // note: can be less than 32
          }
        break;
        }
      case ShaderReflection::Push:    break;
      case ShaderReflection::Count:   break;
      }
    }

  VkDescriptorPoolCreateInfo poolInfo = {};
  poolInfo.sType         = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  poolInfo.maxSets       = std::max(maxResources, maxSamplers);
  poolInfo.flags         = 0;
  poolInfo.poolSizeCount = uint32_t(pSize);
  poolInfo.pPoolSizes    = poolSize;

  VkDescriptorPool ret = VK_NULL_HANDLE;
  vkAssert(vkCreateDescriptorPool(dev.device.impl, &poolInfo, nullptr, &ret));
  return ret;
  }

void VPoolCache::freePool(VkDescriptorPool p) {
  std::lock_guard<std::mutex> guard(sync);
  if(cache.size()>=MaxCache) {
    vkDestroyDescriptorPool(dev.device.impl, p, nullptr);
    return;
    }

  try {
    cache.push_back(p);
    vkResetDescriptorPool(dev.device.impl, p, 0);
    }
  catch(...) {
    vkDestroyDescriptorPool(dev.device.impl, p, nullptr);
    }
  }

VkDescriptorPool VPoolCache::allocPool(const LayoutDesc &l) {
  VkDescriptorPoolSize poolSize[int(ShaderReflection::Class::Count)] = {};
  size_t               pSize   = 0;

  for(size_t i=0; i<MaxBindings; ++i) {
    if(l.stage[i]==Tempest::Detail::ShaderReflection::None)
      continue;
    auto     cls = l.bindings[i];
    uint32_t cnt = l.count[i];
    if((l.runtime & (1u << i))!=0)
      cnt = std::max<uint32_t>(1, l.count[i]);
    switch(cls) {
      case ShaderReflection::Ubo:     addPoolSize(poolSize,pSize,cnt,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);             break;
      case ShaderReflection::Texture: addPoolSize(poolSize,pSize,cnt,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);     break;
      case ShaderReflection::Image:   addPoolSize(poolSize,pSize,cnt,VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE);              break;
      case ShaderReflection::Sampler: addPoolSize(poolSize,pSize,cnt,VK_DESCRIPTOR_TYPE_SAMPLER);                    break;
      case ShaderReflection::SsboR:
      case ShaderReflection::SsboRW:  addPoolSize(poolSize,pSize,cnt,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);             break;
      case ShaderReflection::ImgR:
      case ShaderReflection::ImgRW:   addPoolSize(poolSize,pSize,cnt,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE);              break;
      case ShaderReflection::Tlas:    addPoolSize(poolSize,pSize,cnt,VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR); break;
      case ShaderReflection::Push:    break;
      case ShaderReflection::Count:   break;
      }
    }

  VkDescriptorPoolCreateInfo poolInfo = {};
  poolInfo.sType         = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  poolInfo.maxSets       = 1;
  poolInfo.flags         = 0;
  poolInfo.poolSizeCount = uint32_t(pSize);
  poolInfo.pPoolSizes    = poolSize;

  if(l.isUpdateAfterBind())
    poolInfo.flags |= VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;

  VkDevice dev = this->dev.device.impl;
  VkDescriptorPool ret = VK_NULL_HANDLE;
  vkAssert(vkCreateDescriptorPool(dev,&poolInfo,nullptr,&ret));
  return ret;
  }

VkDescriptorSet VPoolCache::allocDescSet(VkDescriptorPool pool, VkDescriptorSetLayout lay) {
  VkDescriptorSetAllocateInfo allocInfo = {};
  allocInfo.sType              = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  allocInfo.descriptorPool     = pool;
  allocInfo.descriptorSetCount = 1;
  allocInfo.pSetLayouts        = &lay;

  VkDescriptorSet desc = VK_NULL_HANDLE;
  vkAssert(vkAllocateDescriptorSets(dev.device.impl, &allocInfo, &desc));
  return desc;
  }

uint32_t VPoolCache::bindlessCapacity(ShaderReflection::Class cls, size_t size) {
  // The set layout, and with it the pipeline layout of every PSO instance, follows these counts.
  // Large arrays grow in power-of-two steps from a high floor, so a streamed world adding buckets
  // keeps one layout instead of recompiling every pipeline whenever the array size changes.
  // Only the array's own descriptors are copied; the tail stays unwritten (PARTIALLY_BOUND).
  constexpr size_t LargeArray    = 1024;
  constexpr size_t LargeCapacity = 8192;
  if(size<LargeArray)
    return uint32_t(size);
  const auto capacity = dev.roundUpDescriptorCount(cls, std::bit_ceil(std::max(size, LargeCapacity)));
  return uint32_t(std::max<size_t>(size, capacity));
  }

VPoolCache::LayoutDesc VPoolCache::bindlessLayout(const LayoutDesc& layout, const Bindings& binding) {
  auto lx = layout;
  for(uint32_t mask=lx.runtime; mask!=0; mask &= mask-1) {
    const auto i = std::countr_zero(mask);
    if((binding.array & (1u << i))==0 || binding.data[i]==nullptr)
      throw std::logic_error("Missing runtime descriptor array");
    const auto* a = static_cast<const VDescriptorArray*>(binding.data[i]);
    // A different stage can declare a fixed size for the same binding.
    lx.count[i] = std::max(lx.count[i], bindlessCapacity(lx.bindings[i], a->size()));
    }
  return lx;
  }

void VPoolCache::resolveBindlessLayout(const PushBlock& pb, const LayoutDesc& layout, const Bindings& binding,
                                       BindlessLayoutCache* layoutCache,
                                       VkDescriptorSetLayout& outDLay, VkPipelineLayout& outPLay) {
  if(layoutCache!=nullptr && std::popcount(layout.runtime)<=4) {
    uint32_t caps[4] = {};
    uint32_t nCaps   = 0;
    for(uint32_t mask=layout.runtime; mask!=0; mask &= mask-1) {
      const auto i = std::countr_zero(mask);
      if((binding.array & (1u << i))==0 || binding.data[i]==nullptr)
        throw std::logic_error("Missing runtime descriptor array");
      const auto* a = static_cast<const VDescriptorArray*>(binding.data[i]);
      caps[nCaps++] = std::max(layout.count[i], bindlessCapacity(layout.bindings[i], a->size()));
      }
    const auto matches = [&](const BindlessLayoutCache::Entry& e) {
      return e.dLay!=VK_NULL_HANDLE && e.nCaps==nCaps &&
             (nCaps==0 || std::memcmp(e.caps, caps, nCaps*sizeof(uint32_t))==0);
      };
    const uint32_t fastCnt = layoutCache->fastCount.load(std::memory_order_acquire);
    for(uint32_t i=0; i<fastCnt; ++i)
      if(matches(layoutCache->fast[i])) {
        outDLay = layoutCache->fast[i].dLay;
        outPLay = layoutCache->fast[i].pLay;
        return;
        }

    std::lock_guard<SpinLock> guard(layoutCache->sync);
    const uint32_t curFast = layoutCache->fastCount.load(std::memory_order_relaxed);
    for(uint32_t i=0; i<curFast; ++i)
      if(matches(layoutCache->fast[i])) {
        outDLay = layoutCache->fast[i].dLay;
        outPLay = layoutCache->fast[i].pLay;
        return;
        }
    if(matches(layoutCache->overflow)) {
      outDLay = layoutCache->overflow.dLay;
      outPLay = layoutCache->overflow.pLay;
      return;
      }
    const auto lx = bindlessLayout(layout, binding);
    outDLay = dev.setLayouts.findLayout(lx);
    outPLay = dev.psoLayouts.findLayout(pb, outDLay);
    BindlessLayoutCache::Entry e;
    e.nCaps = nCaps;
    for(uint32_t k=0; k<nCaps; ++k)
      e.caps[k] = caps[k];
    e.dLay = outDLay;
    e.pLay = outPLay;
    if(curFast<BindlessLayoutCache::FastCount) {
      layoutCache->fast[curFast] = e;
      layoutCache->fastCount.store(curFast + 1u, std::memory_order_release);
      } else {
      layoutCache->overflow = e;
      }
    return;
    }

  const auto lx = bindlessLayout(layout, binding);
  outDLay = dev.setLayouts.findLayout(lx);
  outPLay = dev.psoLayouts.findLayout(pb, outDLay);
  }

uint64_t VPoolCache::hashBindless(VkDescriptorSetLayout dLay, const Bindings& binding, uint32_t active) {
  return hashBindings(dLay, binding, active);
  }

VPoolCache::Inst VPoolCache::allocBindlessWithLayout(VkDescriptorSetLayout dLay, VkPipelineLayout pLay,
                                                     const LayoutDesc& layout, const Bindings& binding) {
  const uint64_t h = hashBindings(dLay, binding, layout.active);
  return allocBindlessWithLayout(dLay, pLay, layout, binding, h);
  }

VPoolCache::Inst VPoolCache::allocBindlessWithLayout(VkDescriptorSetLayout dLay, VkPipelineLayout pLay,
                                                     const LayoutDesc& layout, const Bindings& binding, uint64_t h) {
  Inst ret;
  ret.dLay = dLay;
  ret.pLay = pLay;

  const uint32_t active = layout.active;

  std::lock_guard<std::mutex> guard(sync);
  if(!descriptorHash.empty()) {
    const size_t mask = descriptorHash.size() - 1;
    size_t slot = size_t(h) & mask;
    for(;;) {
      const uint32_t idx = descriptorHash[slot];
      if(idx == uint32_t(-1))
        break;
      const auto& k = descriptorKeys[idx];
      if(k.hash==h && k.dLay==dLay && sameActiveBindings(descriptors[idx].bindings, binding, active)) {
        ret.set = k.set;
        return ret;
        }
      slot = (slot + 1) & mask;
      }
    }

  const auto lx  = bindlessLayout(layout, binding);
  const auto key = activeBindingsCopy(binding, active);
  ret.set = cacheSet(descriptors, descriptorKeys, descriptorHash, dLay, h, lx, key);
  return ret;
  }

VPoolCache::Inst VPoolCache::allocBindless(const PushBlock& pb, const LayoutDesc& layout, const Bindings& binding,
                                           BindlessLayoutCache* layoutCache) {
  VkDescriptorSetLayout dLay = VK_NULL_HANDLE;
  VkPipelineLayout      pLay = VK_NULL_HANDLE;
  resolveBindlessLayout(pb, layout, binding, layoutCache, dLay, pLay);
  return allocBindlessWithLayout(dLay, pLay, layout, binding);
  }

VPoolCache::SplitInst VPoolCache::allocSplit(const PushBlock& pb, const LayoutDesc& layout, const Bindings& binding) {
  if(((binding.array ^ layout.array) & layout.active)!=0)
    throw std::logic_error("Descriptor binding does not match shader array declaration");
  for(uint32_t mask=layout.array & ~layout.runtime; mask!=0; mask &= mask-1) {
    const auto i = std::countr_zero(mask);
    const auto* a = static_cast<const VDescriptorArray*>(binding.data[i]);
    if(a==nullptr || a->size()!=layout.count[i])
      throw std::logic_error("Incorrect size for fixed descriptor array");
    }

  const auto lx = bindlessLayout(layout, binding);
  const auto scalars = descriptorPart(lx, ~lx.array);
  const auto arrays  = descriptorPart(lx, lx.array);
  const auto scalarLayout = dev.setLayouts.findLayout(scalars);
  const auto arrayLayout  = dev.setLayouts.findLayout(arrays);

  SplitInst ret;
  ret.pLay = dev.psoLayouts.findLayout(pb, scalarLayout, arrayLayout);

  std::lock_guard<std::mutex> guard(sync);
  const auto getSet = [&](const LayoutDesc& part, VkDescriptorSetLayout setLayout) {
    const uint64_t h = hashBindings(setLayout, binding, part.active);
    if(!splitDescriptorHash.empty()) {
      const size_t mask = splitDescriptorHash.size() - 1;
      size_t slot = size_t(h) & mask;
      for(;;) {
        const uint32_t idx = splitDescriptorHash[slot];
        if(idx == uint32_t(-1))
          break;
        const auto& k = splitDescriptorKeys[idx];
        if(k.hash==h && k.dLay==setLayout && sameActiveBindings(splitDescriptors[idx].bindings, binding, part.active))
          return k.set;
        slot = (slot + 1) & mask;
        }
      }

    // Hold only the bindings used by this set so unrelated resources cannot evict it.
    const auto key = activeBindingsCopy(binding, part.active);
    return cacheSet(splitDescriptors, splitDescriptorKeys, splitDescriptorHash, setLayout, h, part, key);
    };

  ret.sets[0] = getSet(scalars, scalarLayout);
  ret.sets[1] = getSet(arrays, arrayLayout);
  return ret;
  }

void VPoolCache::insertHash(std::vector<uint32_t>& table, const std::vector<DSetKey>& keys, uint32_t idx) {
  if(table.empty() || keys.size() * 2 > table.size()) {
    rebuildHash(table, keys);
    return;
    }
  const size_t mask = table.size() - 1;
  size_t slot = size_t(keys[idx].hash) & mask;
  while(table[slot] != uint32_t(-1))
    slot = (slot + 1) & mask;
  table[slot] = idx;
  }

void VPoolCache::rebuildHash(std::vector<uint32_t>& table, const std::vector<DSetKey>& keys) {
  if(keys.empty()) {
    table.clear();
    return;
    }
  size_t cap = 64;
  while(cap < keys.size() * 2)
    cap *= 2;
  table.assign(cap, uint32_t(-1));
  const size_t mask = cap - 1;
  for(uint32_t i = 0; i < uint32_t(keys.size()); ++i) {
    size_t slot = size_t(keys[i].hash) & mask;
    while(table[slot] != uint32_t(-1))
      slot = (slot + 1) & mask;
    table[slot] = i;
    }
  }

VkDescriptorSet VPoolCache::cacheSet(std::vector<DSet>& entries, std::vector<DSetKey>& keys,
                                    std::vector<uint32_t>& hashTable,
                                    VkDescriptorSetLayout setLayout, uint64_t hash,
                                    const LayoutDesc& layout, const Bindings& binding) {
  auto& desc = entries.emplace_back();
  try {
    desc.dLay     = setLayout;
    desc.bindings = binding;
    desc.arrays   = layout.active & binding.array;
    desc.pool     = allocPool(layout);
    desc.set      = allocDescSet(desc.pool, setLayout);
    initDescriptorSet(desc.set, binding, layout);
    keys.push_back(DSetKey{hash, setLayout, desc.set});
    insertHash(hashTable, keys, uint32_t(keys.size() - 1));
    }
  catch(...) {
    if(desc.pool!=VK_NULL_HANDLE)
      vkDestroyDescriptorPool(dev.device.impl, desc.pool, nullptr);
    entries.pop_back();
    throw;
    }

  return desc.set;
  }

void VPoolCache::initDescriptorSet(VkDescriptorSet dset, const Bindings &binding, const LayoutDesc& l) {
  VkCopyDescriptorSet    cpy[MaxBindings] = {};
  uint32_t               cntCpy = 0;

  VPushDescriptor::WriteInfo winfo[MaxBindings] = {};
  VkWriteDescriptorSet       wr   [MaxBindings] = {};
  uint32_t                   cntWr = 0;

  for(size_t i=0; i<MaxBindings; ++i) {
    if((l.active & (1u << i))==0)
      continue;

    VkCopyDescriptorSet& cx = cpy[cntCpy];
    if((binding.array & (1u << i))!=0) {
      // assert((l.runtime & (1u << i))!=0);
      auto arr = reinterpret_cast<const VDescriptorArray*>(binding.data[i]);
      cx.sType           = VK_STRUCTURE_TYPE_COPY_DESCRIPTOR_SET;
      cx.pNext           = nullptr;
      cx.srcSet          = arr->set();
      cx.srcBinding      = 0;
      cx.srcArrayElement = 0;
      cx.dstSet          = dset;
      cx.dstBinding      = uint32_t(i);
      cx.dstArrayElement = 0;
      cx.descriptorCount = uint32_t(arr->size());
      if(cx.descriptorCount>0)
        ++cntCpy;
      continue;
      }

    VPushDescriptor::write(dev, wr[cntWr], winfo[cntWr], uint32_t(i), l.bindings[i],
                           binding.data[i], binding.offset[i], binding.map[i], binding.smp[i]);

    VkWriteDescriptorSet& wx = wr[cntWr];
    wx.dstSet = dset;
    if(wx.descriptorCount>0)
      ++cntWr;
    }

  vkUpdateDescriptorSets(dev.device.impl, cntWr, wr, cntCpy, cpy);
  }

#endif
