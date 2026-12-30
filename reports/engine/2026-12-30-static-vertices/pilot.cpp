#include <vulkan/vulkan.h>
#include "scene.h"
#include <algorithm>
#include <iostream>
#include <thread>
#include <chrono>
#include <cstdlib>

struct Buffer {
  VkBuffer handle;
  VkDeviceMemory memory;
  VkDeviceSize size, allocated;
};
VkDevice dev;
VkPhysicalDevice gpu;
VkQueue queue;
VkCommandPool pool;
float period;
constexpr int W = 512;
constexpr size_t pixels = W * W * 4;
void check(VkResult r) {
  if (r)
    throw std::runtime_error("VkResult " + std::to_string(r));
}
void init(VkInstance &instance) {
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.apiVersion = VK_API_VERSION_1_3;
  VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  ci.pApplicationInfo = &app;
  check(vkCreateInstance(&ci, nullptr, &instance));
  uint32_t n = 1;
  check(vkEnumeratePhysicalDevices(instance, &n, &gpu));
  if (!n)
    throw std::runtime_error("No Vulkan GPU");
  VkPhysicalDeviceProperties p;
  vkGetPhysicalDeviceProperties(gpu, &p);
  std::cout << p.deviceName << " driver=" << p.driverVersion << std::endl;
  period = p.limits.timestampPeriod;
  vkGetPhysicalDeviceQueueFamilyProperties(gpu, &n, nullptr);
  std::vector<VkQueueFamilyProperties> f(n);
  vkGetPhysicalDeviceQueueFamilyProperties(gpu, &n, f.data());
  unsigned family = 0;
  while (family < n && ((f[family].queueFlags & 3) != 3 || f[family].timestampValidBits != 64))
    ++family;
  if (family == n)
    throw std::runtime_error("queue lacks timestamps");
  float priority = 0.3;
  VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
  q.queueFamilyIndex = family;
  q.queueCount = 1;
  q.pQueuePriorities = &priority;
  VkPhysicalDeviceRayQueryFeaturesKHR rq{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
  rq.rayQuery = true;
  VkPhysicalDeviceAccelerationStructureFeaturesKHR as{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR, &rq};
  as.accelerationStructure = true;
  VkPhysicalDeviceBufferDeviceAddressFeatures addr{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES,
                                                   &as};
  addr.bufferDeviceAddress = true;
  VkPhysicalDeviceDynamicRenderingFeatures dyn{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES, &addr};
  dyn.dynamicRendering = true;
  const char *ext[] = {"VK_KHR_acceleration_structure", "VK_KHR_ray_query", "VK_KHR_deferred_host_operations"};
  VkDeviceCreateInfo d{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &dyn};
  d.enabledExtensionCount = 3;
  d.ppEnabledExtensionNames = ext;
  d.pQueueCreateInfos = &q;
  d.queueCreateInfoCount = 1;
  check(vkCreateDevice(gpu, &d, nullptr, &dev));
  vkGetDeviceQueue(dev, family, 0, &queue);
  VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  pc.queueFamilyIndex = family;
  check(vkCreateCommandPool(dev, &pc, nullptr, &pool));
}
VkCommandBuffer begin() {
  VkCommandBuffer cmd;
  VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool,
                                 VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
  check(vkAllocateCommandBuffers(dev, &ai, &cmd));
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  check(vkBeginCommandBuffer(cmd, &bi));
  return cmd;
}
void finish(VkCommandBuffer cmd) {
  check(vkEndCommandBuffer(cmd));
  VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.commandBufferCount = 1;
  si.pCommandBuffers = &cmd;
  check(vkQueueSubmit(queue, 1, &si, nullptr));
  check(vkQueueWaitIdle(queue));
  vkFreeCommandBuffers(dev, pool, 1, &cmd);
}
VkDeviceMemory memory(VkMemoryRequirements r, bool host = false, bool bda = false) {
  VkPhysicalDeviceMemoryProperties p;
  vkGetPhysicalDeviceMemoryProperties(gpu, &p);
  uint32_t flags = host ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
                        : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
  uint32_t i = 0;
  while (i < p.memoryTypeCount &&
         (!(r.memoryTypeBits & (1u << i)) || (p.memoryTypes[i].propertyFlags & flags) != flags))
    ++i;
  if (i == p.memoryTypeCount)
    throw std::runtime_error("no memory type");
  VkMemoryAllocateFlagsInfo f{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, nullptr,
                              VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT};
  VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, bda ? &f : nullptr, r.size, i};
  VkDeviceMemory m;
  check(vkAllocateMemory(dev, &a, nullptr, &m));
  return m;
}
Buffer allocate(VkDeviceSize bytes, VkBufferUsageFlags usage, bool host = false) {
  Buffer b{};
  b.size = bytes;
  VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  info.size = bytes;
  info.usage = usage;
  if (!host)
    info.usage |= VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
  check(vkCreateBuffer(dev, &info, nullptr, &b.handle));
  VkMemoryRequirements r;
  vkGetBufferMemoryRequirements(dev, b.handle, &r);
  b.allocated = r.size;
  b.memory = memory(r, host, !host);
  check(vkBindBufferMemory(dev, b.handle, b.memory, 0));
  return b;
}
void release(Buffer &b) {
  vkDestroyBuffer(dev, b.handle, nullptr);
  vkFreeMemory(dev, b.memory, nullptr);
  b = {};
}
VkDeviceAddress addr(const Buffer &b) {
  VkBufferDeviceAddressInfo i{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, nullptr, b.handle};
  return vkGetBufferDeviceAddress(dev, &i);
}
void *map(Buffer b) {
  void *p;
  check(vkMapMemory(dev, b.memory, 0, b.size, 0, &p));
  return p;
}
void barrier(VkCommandBuffer c) {
  VkMemoryBarrier m{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_WRITE_BIT,
                    VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT};
  vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &m, 0, nullptr,
                       0, nullptr);
}
uint64_t staged = 0;
void upload(Buffer &b, const void *src, size_t size) {
  auto h = allocate(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
  staged = std::max(staged, h.allocated);
  memcpy(map(h), src, size);
  vkUnmapMemory(dev, h.memory);
  auto c = begin();
  VkBufferCopy region{0, 0, size};
  vkCmdCopyBuffer(c, h.handle, b.handle, 1, &region);
  barrier(c);
  finish(c);
  release(h);
}
#include "ray.h"
struct Image {
  VkImage img;
  VkDeviceMemory mem;
  VkImageView view;
  VkImageSubresourceRange range;
  VkDeviceSize bytes;
  explicit Image(bool depth) {
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = depth ? VK_FORMAT_D32_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM;
    ci.extent = {W, W, 1};
    ci.mipLevels = ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
               (depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT
                      : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_STORAGE_BIT);
    check(vkCreateImage(dev, &ci, nullptr, &img));
    VkMemoryRequirements r;
    vkGetImageMemoryRequirements(dev, img, &r);
    bytes = r.size;
    mem = memory(r);
    check(vkBindImageMemory(dev, img, mem, 0));
    VkImageViewCreateInfo v{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    v.image = img;
    v.format = ci.format;
    v.viewType = VK_IMAGE_VIEW_TYPE_2D;
    range = {depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    v.subresourceRange = range;
    check(vkCreateImageView(dev, &v, nullptr, &view));
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img;
    b.subresourceRange = range;
    b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    b.dstAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    auto c = begin();
    vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0,
                         nullptr, 1, &b);
    finish(c);
  }
  ~Image() {
    vkDestroyImageView(dev, view, nullptr);
    vkDestroyImage(dev, img, nullptr);
    vkFreeMemory(dev, mem, nullptr);
  }
};
using Matrix = std::array<float, 16>;
Matrix matrix(float yaw, float pitch, float extent) {
  float x = cosf(yaw), z = sinf(yaw), a = cosf(pitch), b = sinf(pitch);
  return {x / extent, -b * z / extent, -a * z / 16, 0, 0, -a / extent, b / 16, 0,
          z / extent, b * x / extent,  a * x / 16,  0, 0, 0,           .5,     1};
}
VkShaderModule shader(const char *file) {
  std::ifstream f(file, std::ios::binary | std::ios::ate);
  f.exceptions(std::ios::badbit | std::ios::failbit);
  if (f.tellg() <= 0 || size_t(f.tellg()) % 4)
    throw std::runtime_error(file);
  std::vector<uint32_t> v(size_t(f.tellg()) / 4);
  f.seekg(0);
  f.read((char *)v.data(), v.size() * 4);
  VkShaderModuleCreateInfo i{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
  i.codeSize = v.size() * 4;
  i.pCode = v.data();
  VkShaderModule m;
  check(vkCreateShaderModule(dev, &i, nullptr, &m));
  return m;
}
void run(uint32_t stride) {
  Scene s(stride);
  staged = 0;
  auto send = [](auto &v, VkBufferUsageFlags usage) {
    auto b = allocate(v.size() * sizeof(v[0]), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | usage);
    upload(b, v.data(), b.size);
    return b;
  };
  auto vb = send(s.v, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR);
  auto ib = send(s.indices, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR |
                                VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
  auto local = send(s.local, 0), bounds = send(s.bounds, 0);
  Rays rays;
  rays.build(vb, stride, vb.size / stride, ib, s.indices.size());
  Image depth(true), shadow(true), color(false), rt(false);
  auto readback = allocate(pixels * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true);
  std::cout << "stride=" << stride << " vbo=" << vb.allocated << " ibo=" << ib.allocated << " local=" << local.allocated
            << " bounds=" << bounds.allocated << " AS=" << rays.retained << " scratch+instance=" << rays.scratchPeak
            << " resident=" << (vb.allocated + ib.allocated + local.allocated + bounds.allocated + rays.retained)
            << " staging=" << staged << " readback=" << readback.allocated
            << " images=" << (depth.bytes + shadow.bytes + color.bytes + rt.bytes) << std::endl;
  VkDescriptorSetLayoutBinding bindings[] = {
      {0, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1, VK_SHADER_STAGE_COMPUTE_BIT},
      {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_VERTEX_BIT},
      {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT},
      {3, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT},
      {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT}};
  VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  li.bindingCount = 5;
  li.pBindings = bindings;
  VkDescriptorSetLayout setLayout;
  check(vkCreateDescriptorSetLayout(dev, &li, nullptr, &setLayout));
  VkDescriptorPoolSize sizes[] = {{bindings[0].descriptorType, 1},
                                  {bindings[1].descriptorType, 2},
                                  {bindings[3].descriptorType, 1},
                                  {bindings[4].descriptorType, 1}};
  VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  pi.poolSizeCount = 4;
  pi.pPoolSizes = sizes;
  pi.maxSets = 1;
  VkDescriptorPool dp;
  check(vkCreateDescriptorPool(dev, &pi, nullptr, &dp));
  VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, dp, 1, &setLayout};
  VkDescriptorSet ds;
  check(vkAllocateDescriptorSets(dev, &ai, &ds));
  VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  VkSampler sampler;
  check(vkCreateSampler(dev, &si, nullptr, &sampler));
  VkDescriptorBufferInfo vbi{vb.handle, 0, vb.size}, ibi{ib.handle, 0, ib.size};
  VkDescriptorImageInfo rayi{nullptr, rt.view, VK_IMAGE_LAYOUT_GENERAL},
      shadi{sampler, shadow.view, VK_IMAGE_LAYOUT_GENERAL};
  VkWriteDescriptorSetAccelerationStructureKHR asi{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR,
                                                   nullptr, 1, &rays.tlas};
  VkWriteDescriptorSet write[5]{};
  for (unsigned i = 0; i < 5; i++) {
    auto &w = write[i];
    w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    w.dstSet = ds;
    w.dstBinding = i;
    w.descriptorCount = 1;
    w.descriptorType = bindings[i].descriptorType;
  }
  write[0].pNext = &asi;
  write[1].pBufferInfo = &vbi;
  write[2].pBufferInfo = &ibi;
  write[3].pImageInfo = &rayi;
  write[4].pImageInfo = &shadi;
  vkUpdateDescriptorSets(dev, 5, write, 0, nullptr);
  VkPushConstantRange range{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_COMPUTE_BIT, 0, 128};
  VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &setLayout, 1, &range};
  VkPipelineLayout layout;
  check(vkCreatePipelineLayout(dev, &pl, nullptr, &layout));
  uint32_t words = stride / 4;
  VkSpecializationMapEntry entry{0, 0, 4};
  VkSpecializationInfo spec{1, &entry, 4, &words};
  VkPipelineShaderStageCreateInfo stages[] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
                                               VK_SHADER_STAGE_VERTEX_BIT, shader("object.vert.spv"), "main", &spec},
                                              {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
                                               VK_SHADER_STAGE_FRAGMENT_BIT, shader("lit.frag.spv"), "main"},
                                              {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
                                               VK_SHADER_STAGE_COMPUTE_BIT, shader("ray.comp.spv"), "main", &spec}};
  VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
  cp.stage = stages[2];
  cp.layout = layout;
  VkPipeline ray;
  check(vkCreateComputePipelines(dev, nullptr, 1, &cp, nullptr, &ray));
  VkRect2D rect{{0, 0}, {W, W}};
  VkViewport vp{0, 0, W, W, 0, 1};
  auto raster = [&](bool lit) {
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{
        VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, nullptr, 0, 1, &vp, 1, &rect};
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo zs{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    zs.depthTestEnable = true;
    zs.depthWriteEnable = !lit;
    zs.depthCompareOp = lit ? VK_COMPARE_OP_EQUAL : VK_COMPARE_OP_LESS;
    VkPipelineColorBlendAttachmentState blend{};
    blend.colorWriteMask = 15;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = lit;
    cb.pAttachments = &blend;
    VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
    VkPipelineRenderingCreateInfo render{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    render.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;
    render.colorAttachmentCount = lit;
    render.pColorAttachmentFormats = &format;
    VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &render};
    gp.stageCount = lit ? 2 : 1;
    gp.pStages = stages;
    gp.pVertexInputState = &vi;
    gp.pInputAssemblyState = &ia;
    gp.pViewportState = &viewport;
    gp.pRasterizationState = &rs;
    gp.pMultisampleState = &ms;
    gp.pDepthStencilState = &zs;
    gp.pColorBlendState = &cb;
    gp.layout = layout;
    VkPipeline p;
    check(vkCreateGraphicsPipelines(dev, nullptr, 1, &gp, nullptr, &p));
    return p;
  };
  VkPipeline z = raster(false), main = raster(true);
  VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
  qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
  qi.queryCount = 8;
  VkQueryPool queries;
  check(vkCreateQueryPool(dev, &qi, nullptr, &queries));
  std::array<std::vector<double>, 4> timings;
  const auto fps = getenv("GQ_OFFSCREEN_FPS");
  for (int frame = -4; frame < 16; frame++) {
    auto start = std::chrono::steady_clock::now();
    auto view = matrix(-.45f + .06f * frame, -.16f - .034f * frame, 4.2f),
         sun = matrix(.72f + .006f * frame, -.405f, 5.1f);
    auto c = begin();
    vkCmdResetQueryPool(c, queries, 0, 8);
    auto push = [&](Matrix m) {
      Matrix pc[] = {m, sun};
      vkCmdPushConstants(c, layout, range.stageFlags, 0, 128, pc);
    };
    auto draw = [&](Image &d, Matrix m, bool lit) {
      VkRenderingAttachmentInfo za{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
      za.imageView = d.view;
      za.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
      za.loadOp = lit ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
      za.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
      za.clearValue.depthStencil = {1, 0};
      VkRenderingAttachmentInfo ca = za;
      ca.imageView = color.view;
      ca.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
      ca.clearValue.color = {{.06f, .08f, .12f, 1}};
      VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
      ri.renderArea = rect;
      ri.layerCount = 1;
      ri.pDepthAttachment = &za;
      ri.colorAttachmentCount = lit;
      ri.pColorAttachments = &ca;
      vkCmdBeginRendering(c, &ri);
      vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, lit ? main : z);
      vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &ds, 0, nullptr);
      push(m);
      vkCmdBindIndexBuffer(c, ib.handle, 0, VK_INDEX_TYPE_UINT32);
      vkCmdDrawIndexed(c, s.indices.size(), 1, 0, 0, 0);
      vkCmdEndRendering(c);
    };
    for (int k = 0; k < 4; k++) {
      barrier(c);
      vkCmdWriteTimestamp(c, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queries, 2 * k);
      if (k == 0)
        draw(depth, view, false);
      if (k == 1)
        draw(shadow, sun, false);
      if (k == 2)
        draw(depth, view, true);
      if (k == 3) {
        vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_COMPUTE, ray);
        vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &ds, 0, nullptr);
        push(view);
        vkCmdDispatch(c, W / 8, W / 8, 1);
      }
      vkCmdWriteTimestamp(c, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queries, 2 * k + 1);
    }
    barrier(c);
    size_t off = 0;
    for (auto i : {&depth, &shadow, &color, &rt}) {
      VkBufferImageCopy copy{};
      copy.bufferOffset = off;
      copy.imageExtent = {W, W, 1};
      copy.imageSubresource = {i->range.aspectMask, 0, 0, 1};
      vkCmdCopyImageToBuffer(c, i->img, VK_IMAGE_LAYOUT_GENERAL, readback.handle, 1, &copy);
      off += pixels;
    }
    finish(c);
    uint64_t ticks[8];
    check(vkGetQueryPoolResults(dev, queries, 0, 8, sizeof(ticks), ticks, 8,
                                VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
    if (frame >= 0) {
      for (int k = 0; k < 4; k++)
        timings[k].push_back((ticks[2 * k + 1] - ticks[2 * k]) * double(period) / 1000);
      std::ofstream out("f" + std::to_string(stride) + "-" + std::to_string(frame) + ".raw", std::ios::binary);
      out.exceptions(std::ios::badbit | std::ios::failbit);
      out.write((char *)map(readback), readback.size);
      out.close();
      vkUnmapMemory(dev, readback.memory);
    }
    std::this_thread::sleep_until(start + std::chrono::microseconds(1000000 / std::max(1, fps ? atoi(fps) : 10)));
  }
  std::cout << "timestamp_us stride=" << stride << " depth shadow main ray";
  for (auto &t : timings) {
    std::sort(t.begin(), t.end());
    std::cout << " " << (t[7] + t[8]) / 2 << "[" << t.front() << "," << t.back() << "]";
  }
  std::cout << std::endl;
  vkDestroyQueryPool(dev, queries, nullptr);
  for (auto p : {z, main, ray})
    vkDestroyPipeline(dev, p, nullptr);
  for (auto &s : stages)
    vkDestroyShaderModule(dev, s.module, nullptr);
  vkDestroyPipelineLayout(dev, layout, nullptr);
  vkDestroyDescriptorPool(dev, dp, nullptr);
  vkDestroySampler(dev, sampler, nullptr);
  vkDestroyDescriptorSetLayout(dev, setLayout, nullptr);
  rays.releaseAll();
  release(vb);
  release(ib);
  release(local);
  release(bounds);
  release(readback);
}
int main() try {
  VkInstance instance;
  init(instance);
  run(36);
  run(28);
  vkDestroyCommandPool(dev, pool, nullptr);
  vkDestroyDevice(dev, nullptr);
  vkDestroyInstance(instance, nullptr);
} catch (const std::exception &e) {
  std::cerr << e.what() << std::endl;
  return 1;
}
