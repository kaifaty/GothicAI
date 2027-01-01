#if defined(TEMPEST_BUILD_VULKAN)

#include "vallocator.h"

#include "vdevice.h"
#include "vbuffer.h"
#include "vtexture.h"

#include "exceptions/exception.h"

#include <Tempest/Device>
#include <Tempest/Pixmap>
#include <Tempest/Log>

#include <atomic>

using namespace Tempest;
using namespace Tempest::Detail;

bool tempestLoadProbeEnabled();

static std::atomic<size_t> probeBytes{0};

size_t tempestProbeVulkanGpuBytes() {
  return probeBytes.load(std::memory_order_relaxed);
  }

// readback staging buffers from this size on get a memory page of their own
static const size_t ReadbackDedicatedSize = 1024*1024;
// A 128 MiB page can exhaust host-visible VRAM or become fully resident
// in system memory for a single small texture transfer.
static const uint32_t SmallBufferPageSize = 1024*1024;
// large upload buffers (e.g. InstanceStorage::patchGpu) get their own VkDeviceMemory and mmapSync so
// background upload worker writes never block main-thread DrawClusters / UBO / PFX updates on a shared page
static const size_t UploadDedicatedSize   = 512*1024;

static NonUniqResId nextId(){
  static std::atomic_uint32_t i = {};
  uint32_t ix = i.fetch_add(1) % 64u;
  uint64_t b  = uint64_t(1) << ix;
  return NonUniqResId(b);
  }

template<class CreateInfo>
static void applySharingMode(CreateInfo& info, const VDevice& dev, uint32_t (&families)[2],
                             bool allowConcurrent) {
  if(allowConcurrent && dev.props.asyncCompute && dev.props.computeFamily!=uint32_t(-1) &&
     dev.props.computeFamily!=dev.props.graphicsFamily) {
    families[0]                = dev.props.graphicsFamily;
    families[1]                = dev.props.computeFamily;
    info.sharingMode           = VK_SHARING_MODE_CONCURRENT;
    info.queueFamilyIndexCount = 2;
    info.pQueueFamilyIndices   = families;
    } else {
    info.sharingMode           = VK_SHARING_MODE_EXCLUSIVE;
    info.queueFamilyIndexCount = 0;
    info.pQueueFamilyIndices   = nullptr;
    }
  }

VAllocator::VAllocator() {
  }

VAllocator::~VAllocator() {
  }

void VAllocator::setDevice(VDevice &d) {
  dev             = d.device.impl;
  provider.device = &d;
  }

VDevice* VAllocator::device() {
  return provider.device;
  }

uint64_t VAllocator::heapUsage(uint32_t heap) const {
  return heap<provider.heapBytes.size() ? provider.heapBytes[heap].load(std::memory_order_relaxed) : 0;
  }

std::array<uint64_t,VK_MAX_MEMORY_HEAPS> VAllocator::heapUnused() {
  std::array<uint64_t,VK_MAX_MEMORY_HEAPS> ret{};
  allocator.unused([&](uint32_t typeId, uint64_t bytes) {
    const auto heap = provider.device->memoryHeapOf(typeId);
    if(heap<ret.size())
      ret[heap] += bytes;
    });
  return ret;
  }

void VAllocator::Provider::count(uint32_t typeId, size_t size, bool add) {
  if(device==nullptr)
    return;
  const auto heap = device->memoryHeapOf(typeId);
  if(heap>=heapBytes.size())
    return;
  if(add)
    heapBytes[heap].fetch_add(uint64_t(size),std::memory_order_relaxed);
  else
    heapBytes[heap].fetch_sub(uint64_t(size),std::memory_order_relaxed);
  }

void VAllocator::Provider::release(DeviceMemory m, size_t size, uint32_t typeId) {
  if(m.mapped!=nullptr)
    vkUnmapMemory(device->device.impl, m.impl);
  vkFreeMemory(device->device.impl, m.impl, nullptr);
  count(typeId, size, false);
  if(tempestLoadProbeEnabled())
    probeBytes.fetch_sub(size, std::memory_order_relaxed);
  }

VAllocator::Provider::~Provider() {
  if(lastFree.impl!=VK_NULL_HANDLE)
    release(lastFree, lastSize, lastType);
  }

VAllocator::Provider::DeviceMemory VAllocator::Provider::alloc(size_t size, uint32_t typeId) {
  {
  std::lock_guard<std::mutex> guard(syncLast);
  if(lastFree.impl!=VK_NULL_HANDLE){
    if(lastType==typeId && lastSize==size){
      DeviceMemory memory=lastFree;
      lastFree={};
      return memory;
      }
    release(lastFree, lastSize, lastType);
    lastFree={};
    }
  }
  VkDeviceMemory memory=VK_NULL_HANDLE;

  VkMemoryAllocateInfo memoryAllocateInfo;
  memoryAllocateInfo.sType           = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  memoryAllocateInfo.pNext           = nullptr;
  memoryAllocateInfo.allocationSize  = size;
  memoryAllocateInfo.memoryTypeIndex = typeId;

  VkMemoryAllocateFlagsInfo flagsInfo = {};
  if(device->props.hasDeviceAddress) {
    // condition?
    flagsInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO;
    flagsInfo.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
    memoryAllocateInfo.pNext = &flagsInfo;
    }

  auto code = vkAllocateMemory(device->device.impl,&memoryAllocateInfo,nullptr,&memory);
  if(code!=VK_SUCCESS)
    return {};
  DeviceMemory ret;
  ret.impl = memory;
  const VkMemoryPropertyFlags memFlags = device->memoryPropertiesOf(typeId);
  if((memFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)!=0) {
    void* mapped = nullptr;
    if(vkMapMemory(device->device.impl, memory, 0, VK_WHOLE_SIZE, 0, &mapped)==VK_SUCCESS) {
      ret.mapped       = reinterpret_cast<uint8_t*>(mapped);
      ret.hostCoherent = (memFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)!=0;
      }
    }
  count(typeId,size,true);
  if(tempestLoadProbeEnabled())
    probeBytes.fetch_add(size,std::memory_order_relaxed);
  return ret;
  }

void VAllocator::Provider::free(VAllocator::Provider::DeviceMemory m, size_t size, uint32_t typeId) {
  std::lock_guard<std::mutex> guard(syncLast);
  if(lastFree.impl!=VK_NULL_HANDLE)
    release(lastFree, lastSize, lastType);

  lastFree = m;
  lastSize = size;
  lastType = typeId;
  }

static size_t GCD(size_t n1, size_t n2) {
  if(n1==1 || n2==1)
    return 1;

  while(n1!=n2) {
    if(n1<n2)
      n2 = n2 - n1; else
      n1 = n1 - n2;
    }
  return n1;
  }

static size_t LCM(size_t n1, size_t n2)  {
  return n1*n2 / GCD(n1, n2);
  }

VBuffer VAllocator::alloc(const void *mem, size_t size, MemUsage usage, BufferHeap bufHeap) {
  VBuffer ret;
  ret.alloc    = this;
  ret.userSize = size;
  // ret.nonUniqId = nextId();

  if(MemUsage::StorageBuffer==(usage&MemUsage::StorageBuffer) ||
     MemUsage::Transfer     ==(usage&MemUsage::Transfer) ||
     MemUsage::AsStorage    ==(usage&MemUsage::AsStorage)) {
    ret.nonUniqId = nextId();
    }

  uint32_t qFamilies[2] = {};
  VkBufferCreateInfo createInfo={};
  createInfo.sType                 = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  createInfo.pNext                 = nullptr;
  createInfo.flags                 = 0;
  createInfo.size                  = size;
  applySharingMode(createInfo, *provider.device, qFamilies, true);

  if(MemUsage::Transfer==(usage & MemUsage::Transfer))
    createInfo.usage |= VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
  if(MemUsage::VertexBuffer==(usage & MemUsage::VertexBuffer))
    createInfo.usage |= VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
  if(MemUsage::IndexBuffer==(usage & MemUsage::IndexBuffer))
    createInfo.usage |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
  if(MemUsage::UniformBuffer==(usage & MemUsage::UniformBuffer))
    createInfo.usage |= (VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
  if(MemUsage::StorageBuffer==(usage & MemUsage::StorageBuffer))
    createInfo.usage |= (VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);
  if(MemUsage::Descriptor==(usage & MemUsage::Descriptor))
    createInfo.usage |= (VK_BUFFER_USAGE_DESCRIPTOR_HEAP_BIT_EXT);

  if(provider.device->props.raytracing.rayQuery) {
    if(MemUsage::StorageBuffer==(usage & MemUsage::StorageBuffer)) {
      createInfo.usage |= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
      }
    if(MemUsage::ScratchBuffer==(usage & MemUsage::ScratchBuffer)) {
      createInfo.usage |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
      }
    if(MemUsage::AsStorage==(usage & MemUsage::AsStorage))
      createInfo.usage |= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR;
    if(MemUsage::VertexBuffer==(usage & MemUsage::VertexBuffer) ||
       MemUsage::IndexBuffer ==(usage & MemUsage::IndexBuffer))
      createInfo.usage |= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
    }

  if(provider.device->props.hasDeviceAddress) {
    createInfo.usage |= VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    }

  if(MemUsage::Indirect==(usage & MemUsage::Indirect))
    createInfo.usage |= VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;

  vkAssert(vkCreateBuffer(dev,&createInfo,nullptr,&ret.impl));

  MemRequirements memRq={};
  getMemoryRequirements(memRq,ret.impl);
  if(MemUsage::ScratchBuffer==(usage & MemUsage::ScratchBuffer)) {
    memRq.alignment = std::max(memRq.alignment,
                               provider.device->props.accelerationStructureScratchOffsetAlignment);
    }
  if(MemUsage::Descriptor==(usage & MemUsage::Descriptor)) {
    memRq.dedicated   = true;
    memRq.dedicatedRq = true;

    auto& props = provider.device->props;
    memRq.alignment = std::max<size_t>(memRq.alignment, props.resourceDescriptorSize);
    memRq.alignment = std::max<size_t>(memRq.alignment, props.samplerDescriptorSize);
    memRq.alignment = std::max<size_t>(memRq.alignment, props.heapAlignment);
    }
  if(MemUsage::StorageBuffer==(usage & MemUsage::StorageBuffer) && memRq.size>=128) {
    // most gpu's use 128-byte cache line
    memRq.alignment = std::max<size_t>(memRq.alignment, 128);
    }

  uint32_t props[2] = {};
  uint8_t  propsCnt = 1;
  if(bufHeap==BufferHeap::Upload && usage==MemUsage::UniformBuffer) {
    propsCnt = 2;
    props[0] = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    props[1] = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
    }
  else if(bufHeap==BufferHeap::Upload && (usage & MemUsage::StorageBuffer)==MemUsage::StorageBuffer) {
    propsCnt = 2;
    props[0] = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    props[1] = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
    if(memRq.size>=UploadDedicatedSize)
      memRq.dedicated = true;
    }
  else if(bufHeap==BufferHeap::Upload)
    props[0] = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
  else if(bufHeap==BufferHeap::Device)
    props[0] = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
  else if(bufHeap==BufferHeap::Readback) {
    // The CPU reads this memory. Host memory without HOST_CACHED is write-combined on desktop GPUs:
    // reading a 1920x1080 frame out of it took 24-38 ms on an RTX 3080, against 0.6 ms cached.
    propsCnt = 2;
    props[0] = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    props[1] = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
    if(usage==MemUsage::Transfer && memRq.size>=ReadbackDedicatedSize) {
      // the staging buffer of a frame: a page of its own size instead of a default page (128 MB)
      // that lives and dies with it
      memRq.dedicated = true;
      }
    }
  else
    propsCnt = 0;

  for(uint8_t i=0; i<propsCnt; ++i) {
    auto p = VkMemoryPropertyFlagBits(props[i]);
    VDevice::MemIndex memId = provider.device->memoryTypeIndex(memRq.memoryTypeBits,p,VK_IMAGE_TILING_LINEAR);
    if(memId.typeId==uint32_t(-1))
      continue;

    const bool smallUpload = bufHeap==BufferHeap::Upload &&
                             (usage==MemUsage::Transfer || (props[i] & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)!=0);
    memRq.pageSize = (bufHeap==BufferHeap::Readback || smallUpload) ? SmallBufferPageSize : 0;
    // Only device buffers with a separate memory type from mapped buffers
    // and a separate allocation group from optimal images.
    memRq.oldestFirst = bufHeap==BufferHeap::Device && !memId.hostVisible &&
                        provider.device->props.bufferImageGranularity>1;
    ret.page = allocMemory(memRq,memId.heapId,memId.typeId,memId.hostVisible);
    if(!ret.page.page)
      continue;

    if(!commit(ret.page.page->memory,ret.page.page->mmapSync,ret.impl,ret.page.offset,mem,size)) {
      throw std::system_error(Tempest::GraphicsErrc::OutOfHostMemory);
      }
    return ret;
    }

  throw std::system_error(Tempest::GraphicsErrc::OutOfVideoMemory);
  }

VTexture VAllocator::alloc(const Pixmap& pm, uint32_t mip, VkFormat format) {
  VTexture ret;
  ret.alloc     = this;
  ret.nonUniqId = nextId();

  uint32_t qFamilies[2] = {};
  VkImageCreateInfo imageInfo = {};
  imageInfo.sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  imageInfo.imageType     = VK_IMAGE_TYPE_2D;
  imageInfo.extent.width  = pm.w();
  imageInfo.extent.height = pm.h();
  imageInfo.extent.depth  = 1;
  imageInfo.mipLevels     = mip;
  imageInfo.arrayLayers   = 1;
  imageInfo.format        = format;
  imageInfo.tiling        = VK_IMAGE_TILING_OPTIMAL;
  imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  imageInfo.samples       = VK_SAMPLE_COUNT_1_BIT;
  applySharingMode(imageInfo, *provider.device, qFamilies, true);
  imageInfo.usage         = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;

  vkAssert(vkCreateImage(dev, &imageInfo, nullptr, &ret.impl));

  MemRequirements memRq={};
  getImgMemoryRequirements(memRq,ret.impl);

  VDevice::MemIndex memId = provider.device->memoryTypeIndex(memRq.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,VK_IMAGE_TILING_OPTIMAL);
  ret.page = allocMemory(memRq,memId.heapId,memId.typeId,false);

  if(!ret.page.page) {
    ret.alloc = nullptr;
    throw std::system_error(Tempest::GraphicsErrc::OutOfHostMemory);
    }
  if(!commit(ret.page.page->memory,ret.page.page->mmapSync,ret.impl,ret.page.offset)) {
    ret.alloc = nullptr;
    throw std::system_error(Tempest::GraphicsErrc::OutOfHostMemory);
    }
  if(const auto heap=provider.device->memoryHeapOf(memId.typeId); heap<VK_MAX_MEMORY_HEAPS)
    lastTextureHeap.store(int32_t(heap),std::memory_order_relaxed);

  ret.format       = imageInfo.format;
  ret.mipCnt       = mip;
  ret.isFilterable = (provider.device->props.hasFilteredFormat(pm.format()));
  ret.createViews(dev);
  return ret;
  }

VTexture VAllocator::alloc(const uint32_t w, const uint32_t h, const uint32_t d, const uint32_t mip, TextureFormat frm, bool imageStore) {
  VTexture ret;
  ret.alloc     = this;
  ret.nonUniqId = nextId();

  uint32_t qFamilies[2] = {};
  VkImageCreateInfo imageInfo = {};
  imageInfo.sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  imageInfo.imageType     = d==0 ? VK_IMAGE_TYPE_2D : VK_IMAGE_TYPE_3D;
  imageInfo.extent.width  = w;
  imageInfo.extent.height = h;
  imageInfo.extent.depth  = std::max<uint32_t>(d,1);
  imageInfo.mipLevels     = mip;
  imageInfo.arrayLayers   = 1;
  imageInfo.tiling        = VK_IMAGE_TILING_OPTIMAL;
  imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  imageInfo.usage         = 0;
  imageInfo.samples       = VK_SAMPLE_COUNT_1_BIT;
  applySharingMode(imageInfo, *provider.device, qFamilies, Device::AsyncComputeSharingScope::current());
  imageInfo.format        = nativeFormat(frm);

  // hasSamplerFormat also requires blit support for automatic texture mipmaps. Attachments and
  // storage images can still be sampled without mipmap generation (e.g. R11G11B10 on lavapipe).
  VkFormatProperties formatProps = {};
  vkGetPhysicalDeviceFormatProperties(provider.device->physicalDevice, imageInfo.format, &formatProps);
  if((formatProps.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)!=0) {
    imageInfo.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
    // Formats that are required to support VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT
    // must also support VK_FORMAT_FEATURE_TRANSFER_SRC_BIT and VK_FORMAT_FEATURE_TRANSFER_DST_BIT.
    imageInfo.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    }
  if(provider.device->props.hasAttachFormat(frm)) {
    imageInfo.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    }
  if(provider.device->props.hasDepthFormat(frm)) {
    imageInfo.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    }
  if(imageStore) {
    // NOTE: some storage formats are not sample-capable, such as R64_UINT.
    // leaving them as gray area for now.
    imageInfo.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    }

  vkAssert(vkCreateImage(dev, &imageInfo, nullptr, &ret.impl));

  MemRequirements memRq={};
  getImgMemoryRequirements(memRq,ret.impl);

  VDevice::MemIndex memId = provider.device->memoryTypeIndex(memRq.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,VK_IMAGE_TILING_OPTIMAL);
  if(keepImages.load(std::memory_order_relaxed) && !memRq.dedicatedRq) {
    ret.page     = kept.alloc(memRq.size,memRq.alignment,memId.heapId,memId.typeId,false);
    ret.keptPage = ret.page.page!=nullptr;
    }
  if(!ret.page.page)
    ret.page = allocMemory(memRq,memId.heapId,memId.typeId,false);

  if(!ret.page.page) {
    ret.alloc = nullptr;
    throw std::system_error(Tempest::GraphicsErrc::OutOfHostMemory);
    }
  if(!commit(ret.page.page->memory,ret.page.page->mmapSync,ret.impl,ret.page.offset)) {
    ret.alloc = nullptr;
    throw std::system_error(Tempest::GraphicsErrc::OutOfHostMemory);
    }

  ret.format         = imageInfo.format;
  ret.mipCnt         = mip;
  ret.isStorageImage = imageStore;
  ret.is3D           = (imageInfo.imageType==VK_IMAGE_TYPE_3D);
  ret.isFilterable   = (provider.device->props.hasFilteredFormat(frm));
  ret.createViews(dev);
  return ret;
  }

VTransientHeap::VTransientHeap(VAllocator& alloc, VkDeviceMemory mem, size_t size, uint32_t typeId)
  : alloc(&alloc), memory(mem), size(size), typeId(typeId) {
  }

VTransientHeap::VTransientHeap(VAllocator& alloc, const VAllocator::Allocation& page, uint32_t typeId)
  : alloc(&alloc), memory(page.page->memory.impl), size(page.size), typeId(typeId), page(page) {
  }

VTransientHeap::~VTransientHeap() {
  if(alloc!=nullptr && memory!=VK_NULL_HANDLE)
    alloc->freeTransientMemory(*this);
  }

static VkImageCreateInfo makeAliasedAttachmentInfo(const VDevice& device, uint32_t w, uint32_t h,
                                                   TextureFormat frm, uint32_t (&qFamilies)[2]) {
  VkImageCreateInfo imageInfo = {};
  imageInfo.sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  imageInfo.flags         = VK_IMAGE_CREATE_ALIAS_BIT;
  imageInfo.imageType     = VK_IMAGE_TYPE_2D;
  imageInfo.extent.width  = w;
  imageInfo.extent.height = h;
  imageInfo.extent.depth  = 1;
  imageInfo.mipLevels     = 1;
  imageInfo.arrayLayers   = 1;
  imageInfo.tiling        = VK_IMAGE_TILING_OPTIMAL;
  imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  imageInfo.usage         = 0;
  imageInfo.samples       = VK_SAMPLE_COUNT_1_BIT;
  applySharingMode(imageInfo, device, qFamilies, Device::AsyncComputeSharingScope::current());
  imageInfo.format        = nativeFormat(frm);

  VkFormatProperties formatProps = {};
  vkGetPhysicalDeviceFormatProperties(device.physicalDevice, imageInfo.format, &formatProps);
  if((formatProps.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)!=0) {
    imageInfo.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
    imageInfo.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    }
  if(device.props.hasAttachFormat(frm))
    imageInfo.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  if(device.props.hasDepthFormat(frm))
    imageInfo.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
  return imageInfo;
  }

AbstractGraphicsApi::AttachmentMemReq VAllocator::attachmentMemReq(TextureFormat frm, uint32_t w, uint32_t h) const {
  uint32_t qFamilies[2] = {};
  const VkImageCreateInfo imageInfo = makeAliasedAttachmentInfo(*provider.device, w, h, frm, qFamilies);
  VkImage tmp = VK_NULL_HANDLE;
  vkAssert(vkCreateImage(dev, &imageInfo, nullptr, &tmp));
  VkMemoryRequirements memRq = {};
  vkGetImageMemoryRequirements(dev, tmp, &memRq);
  vkDestroyImage(dev, tmp, nullptr);
  AbstractGraphicsApi::AttachmentMemReq req;
  req.size           = size_t(memRq.size);
  req.alignment      = std::max<size_t>(size_t(memRq.alignment), 1u);
  req.memoryTypeBits = memRq.memoryTypeBits;
  return req;
  }

AbstractGraphicsApi::PTransientHeap VAllocator::allocTransientHeap(size_t byteSize, uint32_t memoryTypeBits) {
  if(byteSize==0)
    return {};
  const uint32_t typeMask = (memoryTypeBits==0u) ? ~0u : memoryTypeBits;
  VDevice::MemIndex memId = provider.device->memoryTypeIndex(typeMask, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, VK_IMAGE_TILING_OPTIMAL);
  if(memId.typeId==uint32_t(-1))
    memId = provider.device->memoryTypeIndex(typeMask, VkMemoryPropertyFlagBits(0), VK_IMAGE_TILING_OPTIMAL);
  if(memId.typeId==uint32_t(-1))
    throw std::system_error(Tempest::GraphicsErrc::OutOfVideoMemory);

  if(keepImages.load(std::memory_order_relaxed)) {
    // The images of the heap are aligned from its start: the start suits any of them.
    const size_t heapAlign = 1024*1024;
    const auto   part      = kept.alloc(byteSize,heapAlign,memId.heapId,memId.typeId,false);
    if(part.page!=nullptr)
      return AbstractGraphicsApi::PTransientHeap(new VTransientHeap(*this, part, memId.typeId));
    }

  VkMemoryAllocateInfo allocInfo = {};
  allocInfo.sType           = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  allocInfo.allocationSize  = byteSize;
  allocInfo.memoryTypeIndex = memId.typeId;

  VkDeviceMemory memory = VK_NULL_HANDLE;
  if(vkAllocateMemory(dev, &allocInfo, nullptr, &memory)!=VK_SUCCESS || memory==VK_NULL_HANDLE)
    throw std::system_error(Tempest::GraphicsErrc::OutOfVideoMemory);

  provider.count(memId.typeId, byteSize, true);
  if(tempestLoadProbeEnabled())
    probeBytes.fetch_add(byteSize, std::memory_order_relaxed);
  return AbstractGraphicsApi::PTransientHeap(new VTransientHeap(*this, memory, byteSize, memId.typeId));
  }

void VAllocator::freeTransientMemory(VTransientHeap& heap) {
  if(heap.page.page!=nullptr) {
    kept.free(heap.page);
    return;
    }
  vkFreeMemory(dev, heap.memory, nullptr);
  provider.count(heap.typeId, heap.size, false);
  if(tempestLoadProbeEnabled())
    probeBytes.fetch_sub(heap.size, std::memory_order_relaxed);
  }

void VAllocator::keepImageMemory(bool keep) {
  if(keepImages.exchange(keep)!=keep)
    kept.setKeepEmpty(keep);
  }

VTexture VAllocator::allocAliased(VTransientHeap& heap, size_t offset, uint32_t w, uint32_t h, TextureFormat frm) {
  VTexture ret;
  ret.alloc     = this;
  ret.nonUniqId = nextId();
  ret.heapOwner = AbstractGraphicsApi::PTransientHeap(&heap);

  uint32_t qFamilies[2] = {};
  const VkImageCreateInfo imageInfo = makeAliasedAttachmentInfo(*provider.device, w, h, frm, qFamilies);
  vkAssert(vkCreateImage(dev, &imageInfo, nullptr, &ret.impl));

  VkResult code = VK_SUCCESS;
  {
    // a kept page is shared with images outside of the heap
    std::lock_guard<std::mutex> guard(heap.page.page!=nullptr ? heap.page.page->mmapSync : heap.bindSync);
    code = vkBindImageMemory(dev, ret.impl, heap.memory, VkDeviceSize(heap.page.offset+offset));
  }
  if(code!=VK_SUCCESS) {
    vkDestroyImage(dev, ret.impl, nullptr);
    ret.impl  = VK_NULL_HANDLE;
    ret.alloc = nullptr;
    throw std::system_error(Tempest::GraphicsErrc::OutOfVideoMemory);
    }

  ret.format         = imageInfo.format;
  ret.mipCnt         = 1;
  ret.isStorageImage = false;
  ret.is3D           = false;
  ret.isFilterable   = provider.device->props.hasFilteredFormat(frm);
  ret.createViews(dev);
  return ret;
  }

void VAllocator::free(VAllocator::Allocation &page) {
  if(page.page!=nullptr)
    allocator.free(page);
  }

void VAllocator::free(VTexture &buf) {
  if(buf.imgView!=VK_NULL_HANDLE) {
    buf.destroyViews(dev);
    vkDestroyImage  (dev,buf.impl,nullptr);
    }
  else if(buf.impl!=VK_NULL_HANDLE) {
    vkDestroyImage  (dev,buf.impl,nullptr);
    }
  if(buf.page.page!=nullptr)
    (buf.keptPage ? kept : allocator).free(buf.page);
  }

void VAllocator::getMemoryRequirements(MemRequirements& out, VkBuffer buf) {
  if(provider.device->props.hasMemRq2) {
    VkBufferMemoryRequirementsInfo2KHR bufInfo = {};
    bufInfo.sType  = VK_STRUCTURE_TYPE_BUFFER_MEMORY_REQUIREMENTS_INFO_2_KHR;
    bufInfo.buffer = buf;

    VkMemoryDedicatedRequirementsKHR memDedicatedRq = {};
    memDedicatedRq.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS_KHR;

    VkMemoryRequirements2KHR memReq2 = {};
    memReq2.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2_KHR;
    if(provider.device->props.hasDedicatedAlloc)
      memReq2.pNext = &memDedicatedRq;

    provider.device->vkGetBufferMemoryRequirements2(dev,&bufInfo,&memReq2);

    out.size           = size_t(memReq2.memoryRequirements.size);
    out.alignment      = size_t(memReq2.memoryRequirements.alignment);
    out.memoryTypeBits = memReq2.memoryRequirements.memoryTypeBits;
    out.dedicated =
        (memDedicatedRq.requiresDedicatedAllocation != VK_FALSE) ||
        (memDedicatedRq.prefersDedicatedAllocation  != VK_FALSE);
    out.dedicatedRq = (memDedicatedRq.requiresDedicatedAllocation != VK_FALSE);
    return;
    }

  VkMemoryRequirements memRq={};
  vkGetBufferMemoryRequirements(dev,buf,&memRq);
  out.size           = size_t(memRq.size);
  out.alignment      = size_t(memRq.alignment);
  out.memoryTypeBits = memRq.memoryTypeBits;
  }

void VAllocator::getImgMemoryRequirements(MemRequirements& out, VkImage img) {
  if(provider.device->props.hasMemRq2) {
    VkImageMemoryRequirementsInfo2 bufInfo = {};
    bufInfo.sType  = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2_KHR;
    bufInfo.image  = img;

    VkMemoryDedicatedRequirementsKHR memDedicatedRq = {};
    memDedicatedRq.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS_KHR;

    VkMemoryRequirements2KHR memReq2 = {};
    memReq2.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2_KHR;
    if(provider.device->props.hasDedicatedAlloc)
      memReq2.pNext = &memDedicatedRq;

    provider.device->vkGetImageMemoryRequirements2(dev,&bufInfo,&memReq2);

    out.size           = size_t(memReq2.memoryRequirements.size);
    out.alignment      = size_t(memReq2.memoryRequirements.alignment);
    out.memoryTypeBits = memReq2.memoryRequirements.memoryTypeBits;
    out.dedicated =
        (memDedicatedRq.requiresDedicatedAllocation != VK_FALSE) ||
        (memDedicatedRq.prefersDedicatedAllocation  != VK_FALSE);
    out.dedicatedRq = (memDedicatedRq.requiresDedicatedAllocation != VK_FALSE);
    return;
    }

  VkMemoryRequirements memRq={};
  vkGetImageMemoryRequirements(dev,img,&memRq);
  out.size           = size_t(memRq.size);
  out.alignment      = size_t(memRq.alignment);
  out.memoryTypeBits = memRq.memoryTypeBits;
  }

VAllocator::Allocation VAllocator::allocMemory(const VAllocator::MemRequirements& memRq,
                                               const uint32_t heapId, const uint32_t typeId, bool hostVisible) {
  const size_t align = LCM(memRq.alignment,provider.device->props.nonCoherentAtomSize);
  Allocation ret;
  if(memRq.dedicated) {
    ret = allocator.dedicatedAlloc(memRq.size,align,heapId,typeId,hostVisible);
    if(!ret.page && !memRq.dedicatedRq)
      ret = allocator.alloc(memRq.size,align,heapId,typeId,hostVisible,memRq.pageSize,memRq.oldestFirst);
    } else {
    ret = allocator.alloc(memRq.size,align,heapId,typeId,hostVisible,memRq.pageSize,memRq.oldestFirst);
    }
  return ret;
  }

void VAllocator::alignRange(VkMappedMemoryRange& rgn, size_t nonCoherentAtomSize, size_t& shift) {
  shift = rgn.offset%nonCoherentAtomSize;
  rgn.offset -= shift;
  rgn.size   += shift;

  if(rgn.size%nonCoherentAtomSize!=0)
    rgn.size += nonCoherentAtomSize-rgn.size%nonCoherentAtomSize;
  }

bool VAllocator::fill(VBuffer& dest, uint32_t mem, size_t offset, size_t size) {
  if(size==0)
    return true;
  auto& page = dest.page;
  const auto& dmem = page.page->memory;

  if(dmem.mapped!=nullptr) {
    uint8_t* dst = dmem.mapped + page.offset + offset;
    std::fill_n(reinterpret_cast<uint32_t*>(dst), size/sizeof(uint32_t), mem);
    if(!dmem.hostCoherent) {
      VkMappedMemoryRange rgn={};
      rgn.sType  = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
      rgn.memory = dmem.impl;
      rgn.offset = page.offset+offset;
      rgn.size   = size;
      size_t shift = 0;
      alignRange(rgn,provider.device->props.nonCoherentAtomSize,shift);
      std::lock_guard<std::mutex> g(page.page->mmapSync);
      vkFlushMappedMemoryRanges(dev,1,&rgn);
      }
    return true;
    }

  void* data = nullptr;

  VkMappedMemoryRange rgn={};
  rgn.sType  = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
  rgn.memory = dmem.impl;
  rgn.offset = page.offset+offset;
  rgn.size   = size;

  size_t shift = 0;
  alignRange(rgn,provider.device->props.nonCoherentAtomSize,shift);

  std::lock_guard<std::mutex> g(page.page->mmapSync);
  if(vkMapMemory(dev,dmem.impl,rgn.offset,rgn.size,0,&data)!=VK_SUCCESS)
    return false;

  data = reinterpret_cast<uint8_t*>(data) + shift;
  std::fill_n(reinterpret_cast<uint32_t*>(data), size/sizeof(uint32_t), mem);

  vkFlushMappedMemoryRanges(dev,1,&rgn);
  vkUnmapMemory(dev,dmem.impl);
  return true;
  }

bool VAllocator::update(VBuffer &dest, const void *mem, size_t offset, size_t size) {
  if(size==0)
    return true;
  auto& page = dest.page;
  const auto& dmem = page.page->memory;

  if(dmem.mapped!=nullptr) {
    std::memcpy(dmem.mapped + page.offset + offset, mem, size);
    if(!dmem.hostCoherent) {
      VkMappedMemoryRange rgn={};
      rgn.sType  = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
      rgn.memory = dmem.impl;
      rgn.offset = page.offset+offset;
      rgn.size   = size;
      size_t shift = 0;
      alignRange(rgn,provider.device->props.nonCoherentAtomSize,shift);
      std::lock_guard<std::mutex> g(page.page->mmapSync);
      vkFlushMappedMemoryRanges(dev,1,&rgn);
      }
    return true;
    }

  void* data = nullptr;

  VkMappedMemoryRange rgn={};
  rgn.sType  = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
  rgn.memory = dmem.impl;
  rgn.offset = page.offset+offset;
  rgn.size   = size;

  size_t shift = 0;
  alignRange(rgn,provider.device->props.nonCoherentAtomSize,shift);

  std::lock_guard<std::mutex> g(page.page->mmapSync);
  if(vkMapMemory(dev,dmem.impl,rgn.offset,rgn.size,0,&data)!=VK_SUCCESS)
    return false;

  data = reinterpret_cast<uint8_t*>(data) + shift;
  std::memcpy(data, mem, size);

  vkFlushMappedMemoryRanges(dev,1,&rgn);
  vkUnmapMemory(dev,dmem.impl);
  return true;
  }

void* VAllocator::mappedData(const VBuffer& buf) const {
  if(buf.page.page==nullptr)
    return nullptr;
  const auto& dmem = buf.page.page->memory;
  if(dmem.mapped==nullptr)
    return nullptr;
  return dmem.mapped + buf.page.offset;
  }

void VAllocator::flushMapped(VBuffer& buf, size_t offset, size_t size) {
  if(size==0 || buf.page.page==nullptr)
    return;
  auto& page = buf.page;
  const auto& dmem = page.page->memory;
  if(dmem.mapped==nullptr || dmem.hostCoherent)
    return;
  VkMappedMemoryRange rgn={};
  rgn.sType  = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
  rgn.memory = dmem.impl;
  rgn.offset = page.offset + offset;
  rgn.size   = size;
  size_t shift = 0;
  alignRange(rgn,provider.device->props.nonCoherentAtomSize,shift);
  std::lock_guard<std::mutex> g(page.page->mmapSync);
  vkFlushMappedMemoryRanges(dev,1,&rgn);
  }

bool VAllocator::read(VBuffer &src, void *mem, size_t offset, size_t size) {
  if(size==0)
    return true;
  auto& page = src.page;
  const auto& dmem = page.page->memory;

  if(dmem.mapped!=nullptr) {
    if(!dmem.hostCoherent) {
      VkMappedMemoryRange rgn={};
      rgn.sType  = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
      rgn.memory = dmem.impl;
      rgn.offset = page.offset+offset;
      rgn.size   = size;
      size_t shift = 0;
      alignRange(rgn,provider.device->props.nonCoherentAtomSize,shift);
      std::lock_guard<std::mutex> g(page.page->mmapSync);
      vkInvalidateMappedMemoryRanges(dev,1,&rgn);
      }
    std::memcpy(mem, dmem.mapped + page.offset + offset, size);
    return true;
    }

  void* data = nullptr;

  VkMappedMemoryRange rgn={};
  rgn.sType  = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
  rgn.memory = dmem.impl;
  rgn.offset = page.offset+offset;
  rgn.size   = size;
  size_t shift = 0;
  alignRange(rgn,provider.device->props.nonCoherentAtomSize,shift);

  std::lock_guard<std::mutex> g(page.page->mmapSync);
  if(vkMapMemory(dev,dmem.impl,rgn.offset,rgn.size,0,&data)!=VK_SUCCESS)
    return false;
  vkInvalidateMappedMemoryRanges(dev,1,&rgn);

  data = reinterpret_cast<uint8_t*>(data)+shift;
  std::memcpy(mem,data,size);

  vkUnmapMemory(dev,dmem.impl);
  return true;
  }

uint8_t* VAllocator::mapDescriptorHeap(VBuffer& src) {
  auto& page = src.page;
  const auto& dmem = page.page->memory;
  if(dmem.mapped!=nullptr)
    return dmem.mapped + page.offset;

  void* data = nullptr;

  VkMappedMemoryRange rgn={};
  rgn.sType  = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
  rgn.memory = dmem.impl;
  rgn.offset = page.offset;
  rgn.size   = page.size;
  size_t shift = 0;
  alignRange(rgn,provider.device->props.nonCoherentAtomSize,shift);

  std::lock_guard<std::mutex> g(page.page->mmapSync);
  if(vkMapMemory(dev,dmem.impl,rgn.offset,rgn.size,0,&data)!=VK_SUCCESS)
    return nullptr;
  return reinterpret_cast<uint8_t*>(data);
  }

void VAllocator::unmapDescriptorHeap(VBuffer& src) {
  if(src.page.page==nullptr)
    return;
  if(src.page.page->memory.mapped!=nullptr)
    return;
  vkUnmapMemory(dev, src.page.page->memory.impl);
  }

void VAllocator::flushDescriptorHeap(VBuffer& src) {
  if(src.page.page==nullptr)
    return;
  auto& page = src.page;
  const auto& dmem = page.page->memory;
  if(dmem.mapped!=nullptr && dmem.hostCoherent)
    return;

  VkMappedMemoryRange rgn={};
  rgn.sType  = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
  rgn.memory = dmem.impl;
  rgn.offset = page.offset;
  rgn.size   = page.size;
  size_t shift = 0;
  alignRange(rgn,provider.device->props.nonCoherentAtomSize,shift);

  std::lock_guard<std::mutex> g(page.page->mmapSync);
  vkFlushMappedMemoryRanges(dev,1,&rgn);
  }

bool VAllocator::commit(Provider::DeviceMemory dmem, std::mutex &mmapSync, VkBuffer dest, size_t pageOffset, const void* mem, size_t size) {
  {
    std::lock_guard<std::mutex> g(mmapSync); // on practice bind requires external sync
    if(vkBindBufferMemory(dev,dest,dmem.impl,pageOffset)!=VK_SUCCESS)
      return false;
  }
  if(mem!=nullptr && size>0) {
    if(dmem.mapped!=nullptr) {
      std::memcpy(dmem.mapped + pageOffset, mem, size);
      if(!dmem.hostCoherent) {
        VkMappedMemoryRange rgn={};
        rgn.sType  = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
        rgn.memory = dmem.impl;
        rgn.offset = pageOffset;
        rgn.size   = size;
        size_t shift = 0;
        alignRange(rgn,provider.device->props.nonCoherentAtomSize,shift);
        std::lock_guard<std::mutex> g(mmapSync);
        vkFlushMappedMemoryRanges(dev,1,&rgn);
        }
      return true;
      }

    VkMappedMemoryRange rgn={};
    rgn.sType  = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
    rgn.memory = dmem.impl;
    rgn.offset = pageOffset;
    rgn.size   = size;
    size_t shift = 0;
    alignRange(rgn,provider.device->props.nonCoherentAtomSize,shift);

    std::lock_guard<std::mutex> g(mmapSync);
    void* data=nullptr;
    if(vkMapMemory(dev,dmem.impl,pageOffset,rgn.size,0,&data)!=VK_SUCCESS)
      return false;
    data = reinterpret_cast<uint8_t*>(data)+shift;
    std::memcpy(data, mem, size);
    vkFlushMappedMemoryRanges(dev,1,&rgn);
    vkUnmapMemory(dev,dmem.impl);
    }

  return true;
  }

bool VAllocator::commit(Provider::DeviceMemory dmem, std::mutex& mmapSync, VkImage dest, size_t offset) {
  std::lock_guard<std::mutex> g(mmapSync); // on practice bind requires external sync
  return vkBindImageMemory(dev, dest, dmem.impl, offset)==VkResult::VK_SUCCESS;
  }

#endif
