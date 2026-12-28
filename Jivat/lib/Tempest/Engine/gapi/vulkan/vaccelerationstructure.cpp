#if defined(TEMPEST_BUILD_VULKAN)

#include "vaccelerationstructure.h"

#include "vdevice.h"
#include "vbuffer.h"

#include <algorithm>

using namespace Tempest;
using namespace Tempest::Detail;

void VBlasBuildCtx::pushGeometry(VDevice& dx,
                                 const VBuffer& vbo, size_t vboSz, size_t stride,
                                 const VBuffer& ibo, size_t iboSz, size_t ioffset, IndexClass icls) {
  inputs |= vbo.nonUniqId;
  inputs |= ibo.nonUniqId;
  VkAccelerationStructureBuildRangeInfoKHR range = {};
  range.primitiveCount  = uint32_t(iboSz/3);
  range.primitiveOffset = uint32_t(ioffset*sizeofIndex(icls));
  range.firstVertex     = 0;
  range.transformOffset = 0;

  VkAccelerationStructureGeometryKHR geometry = {};
  geometry.sType                              = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
  geometry.pNext                              = nullptr;
  geometry.geometryType                       = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
  geometry.geometry.triangles.sType           = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
  geometry.geometry.triangles.vertexFormat    = VK_FORMAT_R32G32B32_SFLOAT;
  geometry.geometry.triangles.vertexStride    = stride;
  geometry.geometry.triangles.maxVertex       = uint32_t(vboSz);
  geometry.geometry.triangles.indexType       = nativeFormat(icls);
  geometry.geometry.triangles.transformData   = VkDeviceOrHostAddressConstKHR{};
  geometry.flags                              = VK_GEOMETRY_OPAQUE_BIT_KHR;

  geometry.geometry.triangles.vertexData.deviceAddress = vbo.toDeviceAddress(dx);
  geometry.geometry.triangles.indexData .deviceAddress = ibo.toDeviceAddress(dx);

  this->ranges.push_back(range);
  this->geometry.push_back(geometry);
  maxPrimitiveCounts.push_back(uint32_t(iboSz/3));
  }

VkAccelerationStructureBuildSizesInfoKHR VBlasBuildCtx::buildSizes(VDevice& dx) const {
  auto device                               = dx.device.impl;
  auto vkGetAccelerationStructureBuildSizes = dx.vkGetAccelerationStructureBuildSizes;

  auto buildGeometryInfo = buildCmd(dx, VK_NULL_HANDLE, nullptr);

  VkAccelerationStructureBuildSizesInfoKHR buildSizesInfo = {};
  buildSizesInfo.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;

  vkGetAccelerationStructureBuildSizes(device,
                                       VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
                                       &buildGeometryInfo,
                                       maxPrimitiveCounts.data(),
                                       &buildSizesInfo);
  return buildSizesInfo;
  }

VkAccelerationStructureBuildGeometryInfoKHR VBlasBuildCtx::buildCmd(VDevice& dx, VkAccelerationStructureKHR dest, VBuffer* scratch) const {
  VkAccelerationStructureBuildGeometryInfoKHR buildGeometryInfo = {};
  buildGeometryInfo.sType                     = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
  buildGeometryInfo.pNext                     = nullptr;
  buildGeometryInfo.type                      = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
  buildGeometryInfo.flags                     = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
  buildGeometryInfo.mode                      = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
  buildGeometryInfo.srcAccelerationStructure  = VK_NULL_HANDLE;
  buildGeometryInfo.dstAccelerationStructure  = dest;
  buildGeometryInfo.geometryCount             = uint32_t(geometry.size());
  buildGeometryInfo.pGeometries               = geometry.data();
  buildGeometryInfo.ppGeometries              = nullptr;
  buildGeometryInfo.scratchData.deviceAddress = scratch!=nullptr ? reinterpret_cast<const VBuffer&>(*scratch).toDeviceAddress(dx) : VkDeviceAddress{};
  return buildGeometryInfo;
  }


VAccelerationStructure::VAccelerationStructure(VDevice& dx):owner(dx) {
  }

VAccelerationStructure::~VAccelerationStructure() {
  auto device = owner.device.impl;
  owner.vkDestroyAccelerationStructure(device,impl,nullptr);
  }

void VAccelerationStructure::build(const AbstractGraphicsApi::RtGeometry* geom, size_t size) {
  auto device                        = owner.device.impl;
  auto vkCreateAccelerationStructure = owner.vkCreateAccelerationStructure;

  VBlasBuildCtx ctx;
  for(size_t i=0; i<size; ++i) {
    auto& vbo     = *reinterpret_cast<const VBuffer*>(geom[i].vbo);
    auto  vboSz   = geom[i].vboSz;
    auto  stride  = geom[i].stride;
    auto& ibo     = *reinterpret_cast<const VBuffer*>(geom[i].ibo);
    auto  iboSz   = geom[i].iboSz;
    auto  ioffset = geom[i].ioffset;
    auto  icls    = geom[i].icls;
    ctx.pushGeometry(owner, vbo, vboSz, stride, ibo, iboSz, ioffset, icls);
    }

  const auto buildSizesInfo = ctx.buildSizes(owner);
  if(buildSizesInfo.accelerationStructureSize<=0)
    throw std::system_error(GraphicsErrc::UnsupportedExtension);

  data = owner.allocator.alloc(nullptr, buildSizesInfo.accelerationStructureSize, MemUsage::AsStorage, BufferHeap::Device);
  auto scratch = owner.dataMgr().allocStagingMemory(nullptr, buildSizesInfo.buildScratchSize, MemUsage::ScratchBuffer, BufferHeap::Device);

  DSharedPtr<AbstractGraphicsApi::Buffer*> pScratch(new VBuffer(std::move(scratch)));

  VkAccelerationStructureCreateInfoKHR createInfo = {};
  createInfo.sType         = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
  createInfo.pNext         = nullptr;
  createInfo.createFlags   = 0;
  createInfo.buffer        = data.impl;
  createInfo.offset        = 0;
  createInfo.size          = buildSizesInfo.accelerationStructureSize;
  createInfo.type          = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
  createInfo.deviceAddress = VK_NULL_HANDLE;
  vkCreateAccelerationStructure(device, &createInfo, nullptr, &impl);
  address = toDeviceAddress(owner);

  DSharedPtr<AbstractGraphicsApi::AccelerationStructure*> pThis(this);

  auto& mgr = owner.dataMgr();
  std::unique_ptr<VDevice::DataMgr::Commands> standalone;
  auto* cmd = owner.meshCommands();
  if(cmd==nullptr) {
    standalone = mgr.get();
    cmd = standalone.get();
    cmd->begin(SyncHint::NoPendingReads);
    }
  for(size_t i=0; i<size; ++i) {
    DSharedPtr<const AbstractGraphicsApi::Buffer*> vbo(geom[i].vbo);
    DSharedPtr<const AbstractGraphicsApi::Buffer*> ibo(geom[i].ibo);
    cmd->hold(vbo);
    cmd->hold(ibo);
    }
  cmd->hold(pScratch);
  cmd->hold(pThis);
  cmd->buildBlas(impl,data,ctx,*pScratch.handler);
  if(standalone) {
    cmd->end();
    mgr.submit(std::move(standalone));
    }
  }

VkDeviceAddress VAccelerationStructure::toDeviceAddress(VDevice& dx) const {
  if(address!=0)
    return address;
  auto vkGetAccelerationStructureDeviceAddress = dx.vkGetAccelerationStructureDeviceAddress;

  VkAccelerationStructureDeviceAddressInfoKHR accelerationStructureDeviceAddressInfo = {};
  accelerationStructureDeviceAddressInfo.sType                 = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR;
  accelerationStructureDeviceAddressInfo.accelerationStructure = impl;

  return vkGetAccelerationStructureDeviceAddress(dx.device.impl, &accelerationStructureDeviceAddressInfo);
  }


VTopAccelerationStructure::VTopAccelerationStructure(VDevice& owner)
  : owner(owner) {
  }

VTopAccelerationStructure::~VTopAccelerationStructure() {
  auto device = owner.device.impl;
  owner.vkDestroyAccelerationStructure(device,impl,nullptr);
  owner.descPool.notifyDestroy(this);
  }

void VTopAccelerationStructure::build(const RtInstance* inst, AccelerationStructure*const* as, size_t asSize) {
  auto device                               = owner.device.impl;
  auto vkGetAccelerationStructureBuildSizes = owner.vkGetAccelerationStructureBuildSizes;
  auto vkCreateAccelerationStructure        = owner.vkCreateAccelerationStructure;

  VkAccelerationStructureGeometryInstancesDataKHR geometryInstancesData = {};
  geometryInstancesData.sType                = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
  geometryInstancesData.pNext                = nullptr;
  geometryInstancesData.arrayOfPointers      = VK_FALSE;
  geometryInstancesData.data.deviceAddress   = {};

  VkAccelerationStructureGeometryKHR geometry = {};
  geometry.sType                             = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
  geometry.pNext                             = nullptr;
  geometry.geometryType                      = VK_GEOMETRY_TYPE_INSTANCES_KHR;
  geometry.geometry.instances                = geometryInstancesData;
  geometry.flags                             = 0;

  VkAccelerationStructureBuildGeometryInfoKHR buildGeometryInfo = {};
  buildGeometryInfo.sType                    = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
  buildGeometryInfo.pNext                    = nullptr;
  buildGeometryInfo.type                     = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
  buildGeometryInfo.flags                    = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR | VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR;
  buildGeometryInfo.mode                     = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
  buildGeometryInfo.srcAccelerationStructure = VK_NULL_HANDLE;
  buildGeometryInfo.dstAccelerationStructure = VK_NULL_HANDLE;
  buildGeometryInfo.geometryCount            = 1;
  buildGeometryInfo.pGeometries              = &geometry;
  buildGeometryInfo.ppGeometries             = nullptr;
  buildGeometryInfo.scratchData              = {};

  VkAccelerationStructureBuildSizesInfoKHR buildSizesInfo = {};
  buildSizesInfo.sType                       = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
  buildSizesInfo.pNext                       = nullptr;

  uint32_t numInstances = uint32_t(asSize);
  vkGetAccelerationStructureBuildSizes(device,
                                       VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
                                       &buildGeometryInfo,
                                       &numInstances,
                                       &buildSizesInfo);

  data = owner.allocator.alloc(nullptr, buildSizesInfo.accelerationStructureSize, MemUsage::AsStorage, BufferHeap::Device);

  Detail::DSharedPtr<AbstractGraphicsApi::Buffer*> pBuf;
  if(asSize>0) {
    VBuffer buf = owner.allocator.alloc(nullptr, asSize*sizeof(VkAccelerationStructureInstanceKHR), MemUsage::StorageBuffer | MemUsage::Transfer, BufferHeap::Upload);
    pBuf = Detail::DSharedPtr<AbstractGraphicsApi::Buffer*>(new Detail::VBuffer(std::move(buf)));
    }

  for(size_t i=0; i<asSize; ++i) {
    auto blas = reinterpret_cast<VAccelerationStructure*>(as[i]);

    VkAccelerationStructureInstanceKHR objInstance = {};
    pack(objInstance, inst[i], *blas);
    pBuf.handler->update(&objInstance, i*sizeof(objInstance), sizeof(objInstance));
    }

  auto  scratch = owner.dataMgr().allocStagingMemory(nullptr, buildSizesInfo.buildScratchSize, MemUsage::ScratchBuffer, BufferHeap::Device);
  DSharedPtr<AbstractGraphicsApi::Buffer*> pScratch(new VBuffer(std::move(scratch)));

  VkAccelerationStructureCreateInfoKHR createInfo = {};
  createInfo.sType         = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR,
  createInfo.pNext         = nullptr;
  createInfo.createFlags   = 0;
  createInfo.buffer        = data.impl;
  createInfo.offset        = 0;
  createInfo.size          = buildSizesInfo.accelerationStructureSize;
  createInfo.type          = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
  createInfo.deviceAddress = VK_NULL_HANDLE;
  vkCreateAccelerationStructure(device, &createInfo, nullptr, &impl);

  DSharedPtr<AbstractGraphicsApi::AccelerationStructure*> pThis(this);

  auto cmd = owner.dataMgr().get();
  cmd->begin(SyncHint::NoPendingReads);
  cmd->hold(pScratch);
  cmd->hold(pBuf);
  cmd->hold(pThis);
  cmd->buildTlas(impl,data,pBuf.handler,uint32_t(asSize),*pScratch.handler);
  cmd->end();

  owner.dataMgr().submit(std::move(cmd));
  }

void VTopAccelerationStructure::pack(VkAccelerationStructureInstanceKHR& dst, const RtInstance& inst, const VAccelerationStructure& blas) {
  for(int x=0; x<3; ++x)
    for(int y=0; y<4; ++y)
      dst.transform.matrix[x][y] = inst.mat.at(y,x);
  dst.instanceCustomIndex                    = inst.id;
  dst.mask                                   = inst.mask;
  dst.instanceShaderBindingTableRecordOffset = 0;
  dst.flags                                  = nativeFormat(inst.flags);
  dst.accelerationStructureReference         = blas.toDeviceAddress(blas.owner);
  }

void VTopAccelerationStructure::alloc(size_t cap) {
  auto device = owner.device.impl;

  VkAccelerationStructureGeometryKHR geometry = {};
  geometry.sType                             = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
  geometry.geometryType                      = VK_GEOMETRY_TYPE_INSTANCES_KHR;
  geometry.geometry.instances.sType          = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
  geometry.geometry.instances.arrayOfPointers = VK_FALSE;

  // the flags of VCommandBuffer::buildTlas: sizes depend on them
  VkAccelerationStructureBuildGeometryInfoKHR buildGeometryInfo = {};
  buildGeometryInfo.sType         = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
  buildGeometryInfo.type          = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
  buildGeometryInfo.flags         = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR | VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR;
  buildGeometryInfo.mode          = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
  buildGeometryInfo.geometryCount = 1;
  buildGeometryInfo.pGeometries   = &geometry;

  VkAccelerationStructureBuildSizesInfoKHR buildSizesInfo = {};
  buildSizesInfo.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;

  const uint32_t maxInstances = uint32_t(cap);
  owner.vkGetAccelerationStructureBuildSizes(device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
                                             &buildGeometryInfo, &maxInstances, &buildSizesInfo);
  if(buildSizesInfo.accelerationStructureSize<=0)
    throw std::system_error(GraphicsErrc::UnsupportedExtension);

  data    = owner.allocator.alloc(nullptr, buildSizesInfo.accelerationStructureSize, MemUsage::AsStorage, BufferHeap::Device);
  scratch = owner.allocator.alloc(nullptr, std::max<VkDeviceSize>(buildSizesInfo.buildScratchSize, 1), MemUsage::ScratchBuffer, BufferHeap::Device);

  VkAccelerationStructureCreateInfoKHR createInfo = {};
  createInfo.sType  = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
  createInfo.buffer = data.impl;
  createInfo.offset = 0;
  createInfo.size   = buildSizesInfo.accelerationStructureSize;
  createInfo.type   = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
  vkAssert(owner.vkCreateAccelerationStructure(device, &createInfo, nullptr, &impl));
  capacity = cap;
  }

VkDeviceAddress VTopAccelerationStructure::toDeviceAddress(VDevice& dx) const {
  VkAccelerationStructureDeviceAddressInfoKHR info = {};
  info.sType                 = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR;
  info.accelerationStructure = impl;
  return dx.vkGetAccelerationStructureDeviceAddress(dx.device.impl, &info);
  }

#endif
