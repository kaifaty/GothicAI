#pragma once
#include <algorithm>
#include <stdexcept>

struct Rays {
  VkAccelerationStructureKHR blas{}, tlas{};
  Buffer bottom{}, top{};
  uint64_t retained = 0, scratchPeak = 0;

  template <class T> static T proc(const char *name) {
    auto fn = vkGetDeviceProcAddr(dev, name);
    if (!fn)
      throw std::runtime_error(name);
    return reinterpret_cast<T>(fn);
  }

  void build(const Buffer &vertices, uint32_t stride, uint32_t vertexCount, const Buffer &indices,
             uint32_t indexCount) {
    if ((stride != 36 && stride != 28) || !vertexCount || !indexCount || indexCount % 3 ||
        vertices.size < VkDeviceSize(stride) * vertexCount || indices.size < VkDeviceSize(4) * indexCount)
      throw std::runtime_error("Invalid ray input");

    auto sizes = proc<PFN_vkGetAccelerationStructureBuildSizesKHR>("vkGetAccelerationStructureBuildSizesKHR");
    auto create = proc<PFN_vkCreateAccelerationStructureKHR>("vkCreateAccelerationStructureKHR");
    auto address = proc<PFN_vkGetAccelerationStructureDeviceAddressKHR>("vkGetAccelerationStructureDeviceAddressKHR");
    auto record = proc<PFN_vkCmdBuildAccelerationStructuresKHR>("vkCmdBuildAccelerationStructuresKHR");
    VkPhysicalDeviceAccelerationStructurePropertiesKHR limits{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR};
    VkPhysicalDeviceProperties2 properties{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &limits};
    vkGetPhysicalDeviceProperties2(gpu, &properties);
    const VkDeviceSize mask = limits.minAccelerationStructureScratchOffsetAlignment - 1;
    if (indexCount / 3 > limits.maxPrimitiveCount)
      throw std::runtime_error("BLAS triangle count exceeds device limit");

    VkAccelerationStructureBuildGeometryInfoKHR b{}, t{};
    auto prepare = [&](VkAccelerationStructureBuildGeometryInfoKHR &info, VkAccelerationStructureTypeKHR type,
                       const VkAccelerationStructureGeometryKHR &geom, uint32_t count, Buffer &storage,
                       VkAccelerationStructureKHR &handle) {
      info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
      info.type = type;
      info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
      info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
      info.geometryCount = 1;
      info.pGeometries = &geom;
      VkAccelerationStructureBuildSizesInfoKHR size{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
      sizes(dev, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &count, &size);
      storage = allocate(size.accelerationStructureSize, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR);
      VkAccelerationStructureCreateInfoKHR ci{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
      ci.buffer = storage.handle;
      ci.size = size.accelerationStructureSize;
      ci.type = type;
      check(create(dev, &ci, nullptr, &handle));
      info.dstAccelerationStructure = handle;
      return size.buildScratchSize;
    };

    VkAccelerationStructureGeometryKHR mesh{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
    mesh.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
    mesh.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
    auto &tri = mesh.geometry.triangles;
    tri.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
    tri.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
    tri.vertexStride = stride;
    tri.maxVertex = vertexCount - 1;
    tri.vertexData.deviceAddress = addr(vertices);
    tri.indexType = VK_INDEX_TYPE_UINT32;
    tri.indexData.deviceAddress = addr(indices);
    const auto bs = prepare(b, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, mesh, indexCount / 3, bottom, blas);

    VkAccelerationStructureDeviceAddressInfoKHR query{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR};
    query.accelerationStructure = blas;
    VkAccelerationStructureInstanceKHR instance{};
    for (unsigned i = 0; i < 3; ++i)
      instance.transform.matrix[i][i] = 1.f;
    instance.mask = 0xff;
    instance.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
    instance.accelerationStructureReference = address(dev, &query);
    Buffer input = allocate(sizeof(instance), VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR);
    upload(input, &instance, sizeof(instance));
    VkAccelerationStructureGeometryKHR scene{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
    scene.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
    scene.geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
    scene.geometry.instances.data.deviceAddress = addr(input);
    const auto ts = prepare(t, VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, scene, 1, top, tlas);

    Buffer scratch = allocate(std::max(bs, ts) + mask, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    b.scratchData.deviceAddress = t.scratchData.deviceAddress = (addr(scratch) + mask) & ~mask;
    retained = bottom.allocated + top.allocated;
    scratchPeak = scratch.allocated + input.allocated;
    VkCommandBuffer cmd = begin();
    auto barrier = [&](VkPipelineStageFlags src, VkAccessFlags writes, VkPipelineStageFlags dst, VkAccessFlags reads) {
      VkMemoryBarrier m{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
      m.srcAccessMask = writes;
      m.dstAccessMask = reads;
      vkCmdPipelineBarrier(cmd, src, dst, 0, 1, &m, 0, nullptr, 0, nullptr);
    };
    const auto stage = VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
    const auto read = VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
    const auto write = VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
    VkAccelerationStructureBuildRangeInfoKHR range{};
    const auto *ranges = &range;
    barrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, stage | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            VK_ACCESS_SHADER_READ_BIT | read);
    range.primitiveCount = indexCount / 3;
    record(cmd, 1, &b, &ranges);
    barrier(stage, write | read, stage, write | read);
    range.primitiveCount = 1;
    record(cmd, 1, &t, &ranges);
    barrier(stage, write, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, read);
    finish(cmd);
    ::release(scratch);
    ::release(input);
  }

  void releaseAll() {
    auto destroy = proc<PFN_vkDestroyAccelerationStructureKHR>("vkDestroyAccelerationStructureKHR");
    destroy(dev, tlas, nullptr);
    destroy(dev, blas, nullptr);
    ::release(top);
    ::release(bottom);
    *this = {};
  }
};
