#if defined(TEMPEST_BUILD_VULKAN)

#include "vcommandbuffer.h"

#include <Tempest/Attachment>

#include "vdevice.h"
#include "vcommandpool.h"
#include "vpipeline.h"
#include "vbuffer.h"
#include "vdescriptorarray.h"
#include "vswapchain.h"
#include "vtexture.h"
#include "vframebuffermap.h"
#include "vaccelerationstructure.h"
#include <bit>
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
#include "frameprofile.h"
#include <cstdlib>
#include <cstring>
#endif

using namespace Tempest;
using namespace Tempest::Detail;

#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
// A stage that both waits between the queues block (VDevice::submit): a timestamp of a later one could pass them.
static constexpr auto AfterAsyncWait = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
static constexpr std::string_view AsyncWait = "Async-wait";

VFrameProfileQueries::~VFrameProfileQueries() {
  vkDestroyQueryPool(device,pool,nullptr);
  vkDestroyQueryPool(device,timestamps,nullptr);
  }

bool VFrameProfileQueries::span(const uint64_t* ticks, uint32_t first, uint64_t& ns) const {
  const uint64_t begin=ticks[first]&timestampMask, end=ticks[first+1]&timestampMask;
  // A narrower counter may wrap once between the two samples; a full 64-bit one must not go back.
  if(timestampMask==~uint64_t(0) && end<begin)
    return false;
  ns=uint64_t(double((end-begin)&timestampMask)*timestampPeriod+0.5);
  return true;
  }

void VFrameProfileQueries::addAsync(const std::shared_ptr<VFrameProfileQueries>& query) {
  query->gpuRecord=gpuRecord;
  query->passRecord=passRecord;
  FrameProfile::asyncSubmitted(query->gpuRecord,query->passRecord);
  async.push_back(query);
  }

bool VFrameProfileQueries::readTicks(uint64_t* ticks) const {
  // The fence has signalled: the results are read without waiting, like the statistics.
  return timestamps!=VK_NULL_HANDLE && timestampCount>=2 &&
         vkGetQueryPoolResults(device,timestamps,0,timestampCount,sizeof(uint64_t)*timestampCount,ticks,
                               sizeof(uint64_t),VK_QUERY_RESULT_64_BIT)==VK_SUCCESS;
  }

void VFrameProfileQueries::complete(bool success) {
  if(record!=nullptr) {
    uint64_t triangles=0;
    bool ok=success && valid;
    if(ok && count>0) {
      uint64_t values[MaxQueries]={};
      ok=vkGetQueryPoolResults(device,pool,0,count,sizeof(uint64_t)*count,values,sizeof(uint64_t),
                               VK_QUERY_RESULT_64_BIT)==VK_SUCCESS;
      for(uint32_t i=0;i<count;++i) triangles+=values[i];
      }
    FrameProfile::geometryCompleted(record,triangles,ok);
    record=nullptr;
    }

  completeTimes(success,nullptr,nullptr);
  }

void VFrameProfileQueries::completeTimes(bool success, const VFrameProfileQueries* frame, const uint64_t* graphics) {
  uint64_t ticks[MaxTimestamps]={};
  uint64_t ns=0;
  const bool timed=success && readTicks(ticks);
  const bool whole=timed && span(ticks,0,ns);
  if(frame==nullptr) {
    for(auto& query:async)
      query->completeTimes(success,this,whole ? ticks : nullptr);
    async.clear();
    if(gpuRecord!=nullptr)
      FrameProfile::gpuCompletedNs(gpuRecord,ns,whole);
    } else {
    FrameProfile::asyncCompletedNs(gpuRecord,ns,whole);
    }
  gpuRecord=nullptr;

  // Where this buffer stands in the frame. Queues of a device count the same clock, yet nothing promises that they
  // agree, so the async span has to start after the frame does and end before the graphics queue stops waiting for it.
  const uint64_t* const origin=frame==nullptr ? (whole ? ticks : nullptr) : graphics;
  bool placed=origin!=nullptr && whole;
  if(placed && frame!=nullptr) {
    const auto at=[&](uint64_t tick) { return (tick-origin[0])&timestampMask; };
    placed=frame->timestampMask==timestampMask && at(ticks[0])<=at(ticks[1]) && at(ticks[1])<=at(origin[1]);
    for(const auto& r:frame->regions)
      if(r.timed && r.labelView()==AsyncWait)
        placed=placed && at(ticks[1])<=at(origin[r.first+1]);
    }
  if(passRecord!=nullptr) {
    std::vector<FrameProfile::GpuPass> out;
    out.reserve(regions.size());
    for(const auto& r:regions) {
      FrameProfile::GpuPass pass;
      pass.type          = r.drawCalls>0 ? "render" : "compute";
      const auto lbl     = r.labelView();
      pass.labels        = lbl.empty() ? std::string("unlabelled") : std::string(lbl);
      pass.drawCalls     = r.drawCalls;
      pass.dispatchCalls = r.dispatchCalls;
      pass.valid         = timed && r.timed && span(ticks,r.first,pass.gpuNs);
      pass.async         = frame!=nullptr;
      if(!pass.valid)
        pass.gpuNs=0;
      else if(placed)
        pass.beginNs=uint64_t(double((ticks[r.first]-origin[0])&timestampMask)*timestampPeriod+0.5);
      out.emplace_back(std::move(pass));
      }
    FrameProfile::gpuPassesCompleted(passRecord,std::move(out));
    passRecord=nullptr;
    }
  }

void VCommandBuffer::profileBegin() {
  static const bool passTiming=[] {
    const auto* value=std::getenv("OPENGOTHIC_GPU_PASSES");
    return value!=nullptr && std::strcmp(value,"1")==0;
    }();
  if(!FrameProfile::enabled()) {
    profileQueries.reset();
    return;
    }
  // A fence still owning the previous object reads it on completion: never record into it.
  if(profileQueries==nullptr || profileQueries.use_count()!=1) {
    auto query=std::make_shared<VFrameProfileQueries>();
    query->device=device.device.impl;
    if(device.profilePipelineStatistics && !computeOnly) {
      VkQueryPoolCreateInfo info={};
      info.sType=VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
      info.queryType=VK_QUERY_TYPE_PIPELINE_STATISTICS;
      info.queryCount=VFrameProfileQueries::MaxQueries;
      // Counts GPU-generated indirect/mesh/tessellated triangles as they reach clipping.
      info.pipelineStatistics=VK_QUERY_PIPELINE_STATISTIC_CLIPPING_INVOCATIONS_BIT;
      vkAssert(vkCreateQueryPool(device.device.impl,&info,nullptr,&query->pool));
      }
    const uint32_t bits=computeOnly ? device.asyncTimestampBits : device.timestampBits;
    if(bits>0) {
      VkQueryPoolCreateInfo info={};
      info.sType=VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
      info.queryType=VK_QUERY_TYPE_TIMESTAMP;
      info.queryCount=VFrameProfileQueries::MaxTimestamps;
      vkAssert(vkCreateQueryPool(device.device.impl,&info,nullptr,&query->timestamps));
      query->timestampMask  =bits>=64 ? ~uint64_t(0) : ((uint64_t(1)<<bits)-1);
      query->timestampPeriod=device.timestampPeriod;
      }
    if(vkEncodeBatchEnabled())
      query->regions.reserve(128);
    profileQueries=std::move(query);
    }
  auto& query=*profileQueries;
  query.count=0;
  query.active=false;
  query.valid=true;
  query.passes=passTiming;
  query.regions.clear();
  query.region=size_t(-1);
  query.record=query.gpuRecord=query.passRecord=nullptr;
  query.timestampCount=0;
  if(query.pool!=VK_NULL_HANDLE)
    vkCmdResetQueryPool(impl,query.pool,0,VFrameProfileQueries::MaxQueries);
  if(query.timestamps!=VK_NULL_HANDLE) {
    vkCmdResetQueryPool(impl,query.timestamps,0,VFrameProfileQueries::MaxTimestamps);
    query.timestampCount=2;
    profileTimestamp(0,computeOnly ? AfterAsyncWait : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    }
  }

void VCommandBuffer::profileTimestamp(uint32_t id, VkPipelineStageFlagBits stage) {
  // Bottom of pipe: written once all earlier work of the queue is done, so a region reads
  // from the end of the previous work to the end of its own.
  vkCmdWriteTimestamp(impl,stage,profileQueries->timestamps,id);
  }

void VCommandBuffer::profileRegion(std::string_view tag, VkPipelineStageFlagBits stage) {
  if(profileQueries==nullptr || !profileQueries->passes)
    return;
  auto& query=*profileQueries;
  if(query.region!=size_t(-1)) {
    const auto& r=query.regions[query.region];
    if(r.timed)
      profileTimestamp(r.first+1,stage);
    query.region=size_t(-1);
    }
  if(tag.empty())
    return;
  const size_t idx = query.regions.size();
  auto& r = query.regions.emplace_back();
  if(vkEncodeBatchEnabled() && tag.size()<sizeof(r.labelBuf)) {
    std::memcpy(r.labelBuf, tag.data(), tag.size());
    r.labelBuf[tag.size()] = '\0';
    r.labelLen             = uint8_t(tag.size());
    } else {
    r.labelLen      = uint8_t(-1);
    r.overflowLabel.assign(tag.data(), tag.size());
    }
  r.first=query.timestampCount;
  r.timed=query.timestamps!=VK_NULL_HANDLE && query.timestampCount+2<=VFrameProfileQueries::MaxTimestamps;
  if(r.timed) {
    query.timestampCount+=2;
    // Nothing runs ahead of the first region of an async buffer but the wait for the graphics queue.
    profileTimestamp(r.first,computeOnly && idx==0 ? AfterAsyncWait : stage);
    }
  query.region=idx;
  }

void VCommandBuffer::profileDispatch() {
  if(profileQueries!=nullptr && profileQueries->region!=size_t(-1))
    ++profileQueries->regions[profileQueries->region].dispatchCalls;
  }

void VCommandBuffer::profileDraw() {
  FrameProfile::add(FrameProfile::Amount::DrawCalls,1);
  if(profileQueries==nullptr) return;
  auto& query=*profileQueries;
  if(query.region!=size_t(-1))
    ++query.regions[query.region].drawCalls;
  if(query.pool==VK_NULL_HANDLE) return;
  const bool triangles=curDrawPipeline!=nullptr && curDrawPipeline->tp==Topology::Triangles;
  if(query.active && !triangles) {
    vkCmdEndQuery(impl,query.pool,query.count-1);
    query.active=false;
    }
  if(!query.active && triangles) {
    if(query.count==VFrameProfileQueries::MaxQueries) { query.valid=false; return; }
    vkCmdBeginQuery(impl,query.pool,query.count++,0);
    query.active=true;
    }
  }
#endif

static VkAttachmentLoadOp mkLoadOp(const AccessOp op) {
  switch (op) {
    case AccessOp::Discard:
      return VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    case AccessOp::Preserve:
      return VK_ATTACHMENT_LOAD_OP_LOAD;
    case AccessOp::Clear:
      return VK_ATTACHMENT_LOAD_OP_CLEAR;
    case AccessOp::Readonly:
      return VK_ATTACHMENT_LOAD_OP_LOAD;
    }
  return VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  }

static VkAttachmentStoreOp mkStoreOp(const AccessOp op) {
  switch (op) {
    case AccessOp::Discard:
      return VK_ATTACHMENT_STORE_OP_DONT_CARE;
    case AccessOp::Preserve:
      return VK_ATTACHMENT_STORE_OP_STORE;
    case AccessOp::Clear:
      return VK_ATTACHMENT_STORE_OP_STORE;
    case AccessOp::Readonly:
      return VK_ATTACHMENT_STORE_OP_NONE; // dynamic-rendering guaranties store_op_none
    }
  return VK_ATTACHMENT_STORE_OP_DONT_CARE;
  }

static void toStage(VDevice& dev, VkPipelineStageFlags& stage, VkAccessFlags& access,
                    SyncStage rs, bool isSrc, bool computeOnly) {
  uint32_t ret = 0;
  uint32_t acc = 0;
  if((rs&SyncStage::TransferSrc)==SyncStage::TransferSrc) {
    ret |= VK_PIPELINE_STAGE_TRANSFER_BIT;
    acc |= VK_ACCESS_TRANSFER_READ_BIT;
    }
  if((rs&SyncStage::TransferDst)==SyncStage::TransferDst) {
    ret |= VK_PIPELINE_STAGE_TRANSFER_BIT;
    acc |= VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
    }
  if((rs&SyncStage::TransferHost)==SyncStage::TransferHost) {
    ret |= VK_PIPELINE_STAGE_HOST_BIT;
    acc |= VK_ACCESS_HOST_READ_BIT;
    }

  if((rs&SyncStage::Indirect)==SyncStage::Indirect) {
    ret |= VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT;
    acc |= VK_ACCESS_INDIRECT_COMMAND_READ_BIT;
    }

  if((rs&SyncStage::ComputeRead)==SyncStage::ComputeRead) {
    ret |= VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    acc |= VK_ACCESS_SHADER_READ_BIT;
    acc |= VK_ACCESS_UNIFORM_READ_BIT;
    }
  if((rs&SyncStage::ComputeWrite)==SyncStage::ComputeWrite) {
    ret |= VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    acc |= VK_ACCESS_SHADER_WRITE_BIT;
    }

  if(!computeOnly) {
    if((rs&SyncStage::GraphicsRead)==SyncStage::GraphicsRead) {
      ret |= VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT;
      acc |= VK_ACCESS_SHADER_READ_BIT;
      acc |= VK_ACCESS_UNIFORM_READ_BIT;
      acc |= VK_ACCESS_INDEX_READ_BIT;
      acc |= VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
      }
    if((rs&SyncStage::GraphicsWrite)==SyncStage::GraphicsWrite) {
      ret |= VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT;
      acc |= VK_ACCESS_SHADER_WRITE_BIT;
      }
    if((rs&SyncStage::GraphicsDraw)==SyncStage::GraphicsDraw) {
      ret |= VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
      acc |= VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
      }
    if((rs&SyncStage::GraphicsDepth)==SyncStage::GraphicsDepth) {
      ret |= VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
      acc |= VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
      }
    }

  if(dev.props.raytracing.rayQuery) {
    // ray queries of compute and graphics shaders read the TLAS a build wrote in this command buffer
    if((rs&SyncStage::ComputeRead)==SyncStage::ComputeRead)
      acc |= VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
    if(!computeOnly && (rs&SyncStage::GraphicsRead)==SyncStage::GraphicsRead)
      acc |= VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
    if((rs&SyncStage::RtAsRead)==SyncStage::RtAsRead) {
      ret |= VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
      if(!computeOnly)
        ret |= VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT;
      ret |= VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
      acc |= VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
      acc |= VK_ACCESS_SHADER_READ_BIT; // instances and other inputs of a build
      }
    if((rs&SyncStage::RtAsWrite)==SyncStage::RtAsWrite) {
      ret |= VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
      acc |= VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
      }
    }

  if(ret==0) {
    ret = isSrc ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
    acc = VK_ACCESS_NONE_KHR;
    }
  stage  = VkPipelineStageFlags(ret);
  access = VkAccessFlags(acc);
  }

static void toStage2(VDevice& dev, VkPipelineStageFlags2KHR& stage, VkAccessFlags2KHR& access,
                     SyncStage rs, bool computeOnly) {
  VkPipelineStageFlags2KHR ret = 0;
  VkAccessFlags2KHR        acc = 0;
  if((rs&SyncStage::TransferSrc)==SyncStage::TransferSrc) {
    ret |= VK_PIPELINE_STAGE_2_TRANSFER_BIT_KHR;
    acc |= VK_ACCESS_2_TRANSFER_READ_BIT_KHR;
    }
  if((rs&SyncStage::TransferDst)==SyncStage::TransferDst) {
    ret |= VK_PIPELINE_STAGE_2_TRANSFER_BIT_KHR;
    acc |= VK_ACCESS_2_TRANSFER_READ_BIT_KHR | VK_ACCESS_2_TRANSFER_WRITE_BIT_KHR;
    }
  if((rs&SyncStage::TransferHost)==SyncStage::TransferHost) {
    ret |= VK_PIPELINE_STAGE_2_HOST_BIT_KHR;
    acc |= VK_ACCESS_2_HOST_READ_BIT_KHR;
    }
  if((rs&SyncStage::Indirect)==SyncStage::Indirect) {
    ret |= VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT_KHR;
    acc |= VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT_KHR;
    }
  if((rs&SyncStage::ComputeRead)==SyncStage::ComputeRead) {
    ret |= VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT_KHR;
    acc |= VK_ACCESS_2_SHADER_READ_BIT_KHR | VK_ACCESS_2_UNIFORM_READ_BIT_KHR;
    }
  if((rs&SyncStage::ComputeWrite)==SyncStage::ComputeWrite) {
    ret |= VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT_KHR;
    acc |= VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT_KHR;
    }
  if(!computeOnly) {
    if((rs&SyncStage::GraphicsRead)==SyncStage::GraphicsRead) {
      ret |= VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT_KHR;
      acc |= VK_ACCESS_2_SHADER_READ_BIT_KHR | VK_ACCESS_2_UNIFORM_READ_BIT_KHR |
             VK_ACCESS_2_INDEX_READ_BIT_KHR  | VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT_KHR;
      }
    if((rs&SyncStage::GraphicsWrite)==SyncStage::GraphicsWrite) {
      ret |= VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT_KHR;
      acc |= VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT_KHR;
      }
    if((rs&SyncStage::GraphicsDraw)==SyncStage::GraphicsDraw) {
      ret |= VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT_KHR;
      acc |= VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT_KHR | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT_KHR;
      }
    if((rs&SyncStage::GraphicsDepth)==SyncStage::GraphicsDepth) {
      ret |= VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT_KHR | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT_KHR;
      acc |= VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT_KHR | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT_KHR;
      }
    }
  if(dev.props.raytracing.rayQuery) {
    if((rs&SyncStage::ComputeRead)==SyncStage::ComputeRead)
      acc |= VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR;
    if(!computeOnly && (rs&SyncStage::GraphicsRead)==SyncStage::GraphicsRead)
      acc |= VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR;
    if((rs&SyncStage::RtAsRead)==SyncStage::RtAsRead) {
      ret |= VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT_KHR;
      if(!computeOnly)
        ret |= VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT_KHR;
      ret |= VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
      acc |= VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_2_SHADER_READ_BIT_KHR;
      }
    if((rs&SyncStage::RtAsWrite)==SyncStage::RtAsWrite) {
      ret |= VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
      acc |= VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
      }
    }
  stage  = (ret==0) ? VK_PIPELINE_STAGE_2_NONE_KHR : ret;
  access = (ret==0) ? VK_ACCESS_2_NONE_KHR         : acc;
  }

static VkImageLayout toLayout(ResourceLayout rs, const VTexture* texture) {
  if(rs==ResourceLayout::None)
    return VK_IMAGE_LAYOUT_UNDEFINED;

  if(rs==ResourceLayout::TransferSrc)
    return VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  if(rs==ResourceLayout::TransferDst)
    return VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  if(rs==ResourceLayout::Default) {
    if(texture==nullptr)
      return VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    if(nativeIsDepthFormat(texture->format))
      return VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    if(texture->isStorageImage)
      return VK_IMAGE_LAYOUT_GENERAL;
    return VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }

  if(rs==ResourceLayout::ColorAttach)
    return VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  if(rs==ResourceLayout::DepthReadOnly)
    return VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
  if(rs==ResourceLayout::DepthAttach)
    return VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;

  return VK_IMAGE_LAYOUT_GENERAL;
  }

static VkImage toVkResource(const AbstractGraphicsApi::BarrierDesc& b) {
  if(b.texture!=nullptr) {
    auto& t = *reinterpret_cast<const VTexture*>(b.texture);
    return t.impl;
    }

  auto& s = *reinterpret_cast<const VSwapchain*>(b.swapchain);
  return s.image(b.swId);
  }


VCommandBuffer::VCommandBuffer(VDevice& device, VkCommandPoolCreateFlags flags, bool computeOnly)
  :device(device),
   pool(device, flags, (computeOnly && device.props.computeFamily!=uint32_t(-1))
                         ? device.props.computeFamily : device.props.graphicsFamily),
   pushDescriptors(device),
   computeOnly(computeOnly && device.props.computeFamily!=uint32_t(-1) &&
               device.props.computeFamily!=device.props.graphicsFamily) {
  }

VCommandBuffer::~VCommandBuffer() {
  if(gpuTimer!=VK_NULL_HANDLE)
    vkDestroyQueryPool(device.device.impl,gpuTimer,nullptr);
  if(impl!=nullptr) {
    vkFreeCommandBuffers(device.device.impl,pool.impl,1,&impl);
    }
  if(!freeChunks.empty()) {
    vkFreeCommandBuffers(device.device.impl,pool.impl,uint32_t(freeChunks.size()),freeChunks.data());
    freeChunks.clear();
    }

  if(chunks.size()==0)
    return;

  SmallArray<VkCommandBuffer,MaxCmdChunks> flat(chunks.size());
  auto node = chunks.begin();
  for(size_t i=0; i<chunks.size(); ++i) {
    flat[i] = node->val[i%chunks.chunkSize].impl;
    if((i+1)%chunks.chunkSize==0)
      node = node->next;
    }
  vkFreeCommandBuffers(device.device.impl,pool.impl,uint32_t(chunks.size()),flat.get());
  }

void VCommandBuffer::reset() {
  vkAssert(vkResetCommandPool(device.device.impl,pool.impl,0));

  if(impl!=nullptr) {
    freeChunks.push_back(impl);
    impl = nullptr;
    }
  auto node = chunks.begin();
  if(chunks.size()>0) {
    impl = node->val[0].impl;
    }
  for(size_t i=1; i<chunks.size(); ++i) {
    freeChunks.push_back(node->val[i%chunks.chunkSize].impl);
    if((i+1)%chunks.chunkSize==0)
      node = node->next;
    }
  chunks.clear();

  swapchainSync.reserve(swapchainSync.size());
  swapchainSync.clear();
  swapchainFirstChunk = ~0u;
  asyncJobs.clear();

  bindings          = Bindings();
  curDrawPipeline    = nullptr;
  curCompPipeline    = nullptr;
  boundDrawPipeline  = VK_NULL_HANDLE;
  boundDrawLayout    = VK_NULL_HANDLE;
  boundDrawSet       = VK_NULL_HANDLE;
  boundDrawSetLayout = VK_NULL_HANDLE;
  boundCompPipeline  = VK_NULL_HANDLE;
  boundCompLayout    = VK_NULL_HANDLE;
  boundCompSet       = VK_NULL_HANDLE;
  boundCompSetLayout = VK_NULL_HANDLE;
  pushLayout        = VK_NULL_HANDLE;
  curVbo            = VK_NULL_HANDLE;
  curIbo            = VK_NULL_HANDLE;
  reuseDescriptorArrays = false;
  splitDescriptors      = false;
  pushDescriptors.reset();
  if(vkEncodeBatchEnabled())
    clearBindlessL1(device.descPool.epoch.load(std::memory_order_acquire));
  }

void VCommandBuffer::measureGpuTime() {
  if(computeOnly || device.timestampBits==0 || gpuTimerState==GpuTimer::Recording || impl==nullptr || state==RenderPass)
    return;
  if(gpuTimer==VK_NULL_HANDLE) {
    VkQueryPoolCreateInfo info = {};
    info.sType      = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    info.queryType  = VK_QUERY_TYPE_TIMESTAMP;
    info.queryCount = 4;
    vkAssert(vkCreateQueryPool(device.device.impl,&info,nullptr,&gpuTimer));
    }
  vkCmdResetQueryPool(impl,gpuTimer,0,4);
  // Bottom of pipe: written once all earlier work of the queue is done, so the previous frame is not counted in.
  vkCmdWriteTimestamp(impl,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,gpuTimer,0);
  gpuTimerState = GpuTimer::Recording;
  gpuTimerWait  = false;
  }

void VCommandBuffer::collectGpuTime() {
  const bool pending = gpuTimerState==GpuTimer::Pending;
  gpuTimerState = GpuTimer::None;
  if(!pending)
    return;
  // The owner has waited for the fence of this buffer to record it again: read without a wait of our own. A buffer
  // that was never submitted has no result and is skipped.
  uint64_t       ticks[4] = {};
  const uint32_t count    = gpuTimerWait ? 4 : 2;
  if(vkGetQueryPoolResults(device.device.impl,gpuTimer,0,count,sizeof(ticks),ticks,sizeof(ticks[0]),VK_QUERY_RESULT_64_BIT)!=VK_SUCCESS)
    return;
  const uint64_t mask = device.timestampBits>=64 ? ~uint64_t(0) : ((uint64_t(1)<<device.timestampBits)-1);
  uint64_t       span = ((ticks[1]&mask)-(ticks[0]&mask))&mask; // a narrower counter may wrap once
  if(gpuTimerWait) {
    // the screen gives its image when it is ready to: with vsync that is most of a light frame, and no work of ours
    const uint64_t wait = ((ticks[3]&mask)-(ticks[2]&mask))&mask;
    if(wait<span)
      span -= wait;
    }
  device.gpuTimeNs    .store(uint64_t(double(span)*device.timestampPeriod+0.5),std::memory_order_relaxed);
  device.gpuTimeSerial.fetch_add(1,std::memory_order_release);
  }

void VCommandBuffer::begin(SyncHint hint) {
  collectGpuTime();
  state  = Idle;
  curVbo = VK_NULL_HANDLE;
  curIbo = VK_NULL_HANDLE;
  pushData.size  = 0;
  pushData.durty = true;
  if(chunks.size()>0)
    reset();
  else if(vkEncodeBatchEnabled())
    clearBindlessL1(device.descPool.epoch.load(std::memory_order_acquire));

  if(hint==Detail::SyncHint::NoPendingReads)
    resState.clearReaders();

  if(impl==nullptr) {
    newChunk();
    } else {
    VkCommandBufferBeginInfo beginInfo = {};
    beginInfo.sType            = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags            = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    beginInfo.pInheritanceInfo = nullptr;
    vkAssert(vkBeginCommandBuffer(impl,&beginInfo));
    }
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  profileBegin();
#endif
  }

void VCommandBuffer::begin() {
  begin(SyncHint::None);
  }

void VCommandBuffer::end() {
  if(isDbgRegion) {
    device.vkCmdDebugMarkerEnd(impl);
    isDbgRegion = false;
    }
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  profileRegion("");
#endif
  swapchainSync.reserve(swapchainSync.size());
  resState.finalize(*this);
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  if(profileQueries!=nullptr && profileQueries->timestamps!=VK_NULL_HANDLE)
    profileTimestamp(1);
#endif
  if(gpuTimerState==GpuTimer::Recording) {
    vkCmdWriteTimestamp(impl,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,gpuTimer,1);
    gpuTimerState = GpuTimer::Pending;
    }
  state = NoRecording;

  pushChunk();

  auto node = chunks.begin();
  for(size_t i=0; i<chunks.size(); ++i) {
    auto cmd = node->val[i%chunks.chunkSize].impl;
    vkAssert(vkEndCommandBuffer(cmd));
    if((i+1)%chunks.chunkSize==0)
      node = node->next;
    }
  }

bool VCommandBuffer::isRecording() const {
  return state!=NoRecording;
  }

void VCommandBuffer::beginRendering(const FrameBufferDesc& fbo, size_t fboSize, uint32_t width, uint32_t height) {
  for(size_t i=0; i<fboSize; ++i) {
    if(fbo.sw[i]!=nullptr)
      addDependency(*reinterpret_cast<VSwapchain*>(fbo.sw[i]), fbo.imgId[i]);
    }
  resState.beginRendering(*this,fbo);
  if(state==Idle) {
    // flush right before end of the render-pass, otherwise
    resState.flush(*this);
    }

  bindings.read          = NonUniqResId::I_None;
  bindings.write         = NonUniqResId::I_None;
  bindings.host          = false;
  bindings.dirtyGraphics = ~uint32_t(0);
  bindings.dirtyCompute  = ~uint32_t(0);
  bindings.syncedRead    = 0;
  bindings.syncedWrite   = 0;
  boundDrawPipeline      = VK_NULL_HANDLE;
  boundDrawSet           = VK_NULL_HANDLE;
  boundDrawSetLayout     = VK_NULL_HANDLE;

  if(state!=Idle) {
    newChunk();
    }

  {
    VkRenderingAttachmentInfoKHR colorAtt[MaxFramebufferAttachments] = {};
    VkRenderingAttachmentInfoKHR depthAtt = {};

    VkRenderingInfoKHR info = {};
    info.sType                = VK_STRUCTURE_TYPE_RENDERING_INFO_KHR;
    info.flags                = 0;
    info.renderArea.offset    = {0, 0};
    info.renderArea.extent    = {width,height};
    info.layerCount           = 1;
    info.viewMask             = 0;
    info.colorAttachmentCount = 0;
    info.pColorAttachments    = colorAtt;

    passDyn.sType                   = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR;
    passDyn.pNext                   = nullptr;
    passDyn.viewMask                = info.viewMask;
    passDyn.colorAttachmentCount    = 0;
    passDyn.pColorAttachmentFormats = passDyn.colorFrm;
    passDyn.depthAttachmentFormat   = VK_FORMAT_UNDEFINED;

    VkImageView imageView   = VK_NULL_HANDLE;
    VkFormat    imageFormat = VK_FORMAT_UNDEFINED;
    for(size_t i=0; i<fboSize; ++i) {
      if(fbo.sw[i] != nullptr) {
        auto& t = *reinterpret_cast<VSwapchain*>(fbo.sw[i]);
        imageView   = t.view(fbo.imgId[i]);
        imageFormat = t.format();
        }
      else {
        auto &t = *reinterpret_cast<VTexture*>(fbo.att[i]);
        imageView   = t.fboView(0);
        imageFormat = t.format;
        }

      auto& att = isDepthFormat(fbo.frm[i]) ? depthAtt : colorAtt[info.colorAttachmentCount];
      att.sType     = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO_KHR;
      att.imageView = imageView;

      if(isDepthFormat(fbo.frm[i])) {
        if(fbo.desc[i].load==AccessOp::Readonly)
          att.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL; else
          att.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        info.pDepthAttachment = &att;
        passDyn.depthAttachmentFormat = imageFormat;
        auto& clr = att.clearValue;
        clr.depthStencil.depth = fbo.desc[i].clear.x;
        } else {
        passDyn.colorFrm[info.colorAttachmentCount] = imageFormat;
        ++info.colorAttachmentCount;

        att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        auto& clr = att.clearValue;
        clr.color.float32[0] = fbo.desc[i].clear.x;
        clr.color.float32[1] = fbo.desc[i].clear.y;
        clr.color.float32[2] = fbo.desc[i].clear.z;
        clr.color.float32[3] = fbo.desc[i].clear.w;
        }

      att.resolveMode        = VK_RESOLVE_MODE_NONE;
      att.resolveImageView   = VK_NULL_HANDLE;
      att.resolveImageLayout = VK_IMAGE_LAYOUT_UNDEFINED;
      att.loadOp             = mkLoadOp(fbo.desc[i].load);
      att.storeOp            = mkStoreOp(fbo.desc[i].store);
      }
    passDyn.colorAttachmentCount = info.colorAttachmentCount;
    vkCmdBeginRenderingKHR(impl,&info);
  }
  state = RenderPass;

  // setup dynamic state
  // https://www.khronos.org/registry/vulkan/specs/1.1-extensions/html/vkspec.html#pipelines-dynamic-state
  setViewport(Rect(0,0,int32_t(width),int32_t(height)));
  setScissor (Rect(0,0,int32_t(width),int32_t(height)));
  }

void VCommandBuffer::endRendering() {
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  if(profileQueries!=nullptr && profileQueries->active) {
    vkCmdEndQuery(impl,profileQueries->pool,profileQueries->count-1);
    profileQueries->active=false;
    }
#endif
  vkCmdEndRenderingKHR(impl);
  resState.onUavUsage(bindings.read, bindings.write, PipelineStage::S_Graphics);
  resState.flush(*this);
  resState.endRendering(*this);

  state = PostRenderPass;
  }

void VCommandBuffer::setPipeline(AbstractGraphicsApi::Pipeline& p) {
  VPipeline& px   = reinterpret_cast<VPipeline&>(p);

  if(device.props.hasDescriptorHeap) {
    const auto prevPushSize = curDrawPipeline ? curDrawPipeline->pb.size : 0;

    auto rp   = (passRp!=nullptr ? passRp->pass : VK_NULL_HANDLE);
    auto inst = px.instance(passDyn, rp, VK_NULL_HANDLE, px.defaultStride);
    vkCmdBindPipeline(impl, VK_PIPELINE_BIND_POINT_GRAPHICS, inst);

    pushData.durty = pushData.durty || px.pb.size!=prevPushSize;
    if(px.pb.size!=prevPushSize)
      bindings.dirtyGraphics |= px.layout.active;
    curDrawPipeline   = &px;
    boundDrawPipeline = inst;
    boundDrawLayout   = VK_NULL_HANDLE;
    vboStride         = px.defaultStride;
    return;
    }

  if(curDrawPipeline==&px && vboStride==px.defaultStride && boundDrawPipeline!=VK_NULL_HANDLE)
    return;

  curDrawPipeline   = &px;
  vboStride         = px.defaultStride;
  boundDrawPipeline = VK_NULL_HANDLE;
  }

void VCommandBuffer::setComputePipeline(AbstractGraphicsApi::CompPipeline& p) {
  state = Compute;
  auto& px = reinterpret_cast<VCompPipeline&>(p);

  if(device.props.hasDescriptorHeap) {
    const auto prevPushSize = curCompPipeline ? curCompPipeline->pb.size : 0;

    auto inst = px.instance(VK_NULL_HANDLE);
    vkCmdBindPipeline(impl, VK_PIPELINE_BIND_POINT_COMPUTE, inst);

    pushData.durty         = pushData.durty || px.pb.size!=prevPushSize;
    bindings.dirtyCompute |= ~uint32_t(0);
    curCompPipeline        = &px;
    boundCompPipeline      = inst;
    boundCompLayout        = VK_NULL_HANDLE;
    return;
    }

  if(curCompPipeline==&px && boundCompPipeline!=VK_NULL_HANDLE)
    return;

  curCompPipeline   = &px;
  boundCompPipeline = VK_NULL_HANDLE;
  }

void VCommandBuffer::setGraphicsDescriptorArrayReuse(bool enabled) {
  reuseDescriptorArrays = enabled;
  }

void VCommandBuffer::dispatch(size_t x, size_t y, size_t z) {
  implSetUniforms(PipelineStage::S_Compute);
  implSetPushData(PipelineStage::S_Compute);
  resState.onUavUsage(bindings.read, bindings.write, PipelineStage::S_Compute, bindings.host);
  resState.flush(*this);
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  profileDispatch();
#endif
  vkCmdDispatch(impl,uint32_t(x),uint32_t(y),uint32_t(z));
  }

void VCommandBuffer::dispatchIndirect(const AbstractGraphicsApi::Buffer& indirect, size_t offset) {
  const VBuffer& ind = reinterpret_cast<const VBuffer&>(indirect);

  implSetUniforms(PipelineStage::S_Compute);
  implSetPushData(PipelineStage::S_Compute);
  // Indirect arguments are fetched before the compute shader runs; record S_Indirect before S_Compute
  // so consuming prior writes into S_Indirect does not clear S_Compute writes produced by this dispatch.
  resState.onUavUsage(ind.nonUniqId, NonUniqResId::I_None, PipelineStage::S_Indirect);
  resState.onUavUsage(bindings.read, bindings.write, PipelineStage::S_Compute, bindings.host);
  resState.flush(*this);

#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  profileDispatch();
#endif
  vkCmdDispatchIndirect(impl, ind.impl, VkDeviceSize(offset));
  }

void VCommandBuffer::setPushData(const void* data, size_t size) {
  if(pushData.size==size && std::memcmp(pushData.data, data, size)==0)
    return;
  pushData.size = uint8_t(size);
  std::memcpy(pushData.data, data, size);

  pushData.durty = true;
  }

void VCommandBuffer::handleSync(const ShaderReflection::LayoutDesc& lay, const ShaderReflection::SyncDesc& sync, PipelineStage st) {
  uint32_t readMask  = lay.active & sync.read;
  uint32_t writeMask = lay.active & sync.write;
  if(st!=PipelineStage::S_Graphics) {
    bindings.read  = NonUniqResId::I_None;
    bindings.write = NonUniqResId::I_None;
    bindings.host  = false;
    } else {
    readMask  &= ~bindings.syncedRead;
    writeMask &= ~bindings.syncedWrite;
    }

  uint32_t mask = readMask | writeMask;
  if(mask==0)
    return;
  if(st==PipelineStage::S_Graphics) {
    bindings.syncedRead  |= readMask;
    bindings.syncedWrite |= writeMask;
    }

  for(; mask!=0; mask &= mask-1) {
    const size_t i         = std::countr_zero(mask);
    NonUniqResId nonUniqId = NonUniqResId::I_None;
    auto         data      = bindings.data[i];
    if(data==nullptr)
      continue;
    switch(lay.bindings[i]) {
      case ShaderReflection::Texture:
      case ShaderReflection::Image:
      case ShaderReflection::ImgR:
      case ShaderReflection::ImgRW: {
        if((bindings.array & (1u << i))!=0) {
          nonUniqId = reinterpret_cast<VDescriptorArray*>(data)->nonUniqId;
          } else {
          nonUniqId = reinterpret_cast<VTexture*>(data)->nonUniqId;
          }
        break;
        }
      case ShaderReflection::Ubo:
      case ShaderReflection::SsboR:
      case ShaderReflection::SsboRW: {
        if((bindings.array & (1u << i))!=0) {
          nonUniqId = reinterpret_cast<VDescriptorArray*>(data)->nonUniqId;
          } else {
          auto buf = reinterpret_cast<VBuffer*>(data);
          nonUniqId = buf->nonUniqId;
          if(lay.bindings[i]==ShaderReflection::SsboRW)
            bindings.host |= buf->isHostVisible();
          }
        break;
        }
      case ShaderReflection::Tlas: {
        //NOTE: Tlas tracking is not really implemented
        assert((bindings.array & (1u << i))==0);
        nonUniqId = reinterpret_cast<VTopAccelerationStructure*>(data)->data.nonUniqId;
        break;
        }
      case ShaderReflection::Sampler:
      case ShaderReflection::Push:
      case ShaderReflection::Count:
        break;
      }

    if(readMask & (1u<<i))
      bindings.read |= nonUniqId;
    if(writeMask & (1u<<i))
      bindings.write |= nonUniqId;
    }
  }

void VCommandBuffer::clearBindlessL1(uint64_t newEpoch) {
  for(auto& set : bindlessL1)
    for(auto& e : set)
      e.set = VK_NULL_HANDLE;
  bindlessL1Epoch = newEpoch;
  }

VkDescriptorSet VCommandBuffer::lookupBindlessL1(VkDescriptorSetLayout dLay, uint32_t active, uint64_t hash) const {
  const size_t   setIdx  = size_t(hash) & (BindlessL1Sets - 1);
  const uint32_t arrMask = bindings.array & active;
  for(size_t w=0; w<BindlessL1Ways; ++w) {
    const auto& e = bindlessL1[setIdx][w];
    if(e.set==VK_NULL_HANDLE || e.hash!=hash || e.dLay!=dLay || e.active!=active || e.arrayMask!=arrMask)
      continue;
    bool match = true;
    for(uint32_t mask=active; mask!=0; mask &= mask - 1u) {
      const auto i = std::countr_zero(mask);
      if(e.data[i]!=bindings.data[i]) {
        match = false;
        break;
        }
      if((arrMask & (1u << i))==0 &&
         (e.offset[i]!=bindings.offset[i] || e.smp[i]!=bindings.smp[i] || e.map[i]!=bindings.map[i])) {
        match = false;
        break;
        }
      }
    if(match)
      return e.set;
    }
  return VK_NULL_HANDLE;
  }

void VCommandBuffer::storeBindlessL1(VkDescriptorSetLayout dLay, uint32_t active, uint64_t hash, VkDescriptorSet set) {
  if(set==VK_NULL_HANDLE)
    return;
  const size_t setIdx = size_t(hash) & (BindlessL1Sets - 1);
  size_t way = bindlessL1Next[setIdx] & 1u;
  if(bindlessL1[setIdx][0].set==VK_NULL_HANDLE)
    way = 0;
  else if(bindlessL1[setIdx][1].set==VK_NULL_HANDLE)
    way = 1;
  bindlessL1Next[setIdx] = uint8_t(way ^ 1u);

  auto& e = bindlessL1[setIdx][way];
  e.hash      = hash;
  e.dLay      = dLay;
  e.set       = set;
  e.active    = active;
  e.arrayMask = bindings.array & active;
  for(uint32_t mask=active; mask!=0; mask &= mask - 1u) {
    const auto i = std::countr_zero(mask);
    e.data[i] = bindings.data[i];
    if((e.arrayMask & (1u << i))==0) {
      e.offset[i] = bindings.offset[i];
      e.smp[i]    = bindings.smp[i];
      e.map[i]    = bindings.map[i];
      }
    }
  }

void VCommandBuffer::implSetUniforms(const PipelineStage st) {
  using PushBlock  = ShaderReflection::PushBlock;
  using LayoutDesc = ShaderReflection::LayoutDesc;
  using SyncDesc   = ShaderReflection::SyncDesc;

  const LayoutDesc*                lay           = nullptr;
  const SyncDesc*                  sync          = nullptr;
  const PushBlock*                 pb            = nullptr;
  VPoolCache::BindlessLayoutCache* bindlessCache = nullptr;

  VkDescriptorSetLayout dLay      = VK_NULL_HANDLE;
  VkPipelineLayout      pLay      = VK_NULL_HANDLE;
  VkPipelineBindPoint   bindPoint = VK_PIPELINE_BIND_POINT_MAX_ENUM;
  bool                  split     = false;
  bool                  usePush   = false;

  switch(st) {
    case PipelineStage::S_Graphics:
      lay           = &curDrawPipeline->layout;
      sync          = &curDrawPipeline->sync;
      pb            = &curDrawPipeline->pb;
      dLay          = curDrawPipeline->descSetLayout;
      pLay          = curDrawPipeline->pipelineLayout;
      bindlessCache = &curDrawPipeline->bindlessCache;
      bindPoint     = VK_PIPELINE_BIND_POINT_GRAPHICS;
      split         = reuseDescriptorArrays && curDrawPipeline->canSplitDescriptors();
      usePush       = curDrawPipeline->usesPushDescriptors;
      if(boundDrawPipeline!=VK_NULL_HANDLE && (bindings.dirtyGraphics & lay->active)==0 && split==splitDescriptors)
        return;
      break;
    case PipelineStage::S_Compute:
      lay           = &curCompPipeline->layout;
      sync          = &curCompPipeline->sync;
      pb            = &curCompPipeline->pb;
      dLay          = curCompPipeline->descSetLayout;
      pLay          = curCompPipeline->pipelineLayout;
      bindlessCache = &curCompPipeline->bindlessCache;
      bindPoint     = VK_PIPELINE_BIND_POINT_COMPUTE;
      usePush       = curCompPipeline->usesPushDescriptors;
      if(boundCompPipeline!=VK_NULL_HANDLE && (bindings.dirtyCompute & lay->active)==0)
        return;
      break;
    default:
      return;
    }

  handleSync(*lay, *sync, st);

  if(device.props.hasDescriptorHeap) {
    if(lay->active==0) {
      if(st==PipelineStage::S_Graphics)
        bindings.dirtyGraphics = 0; else
        bindings.dirtyCompute  = 0;
      return;
      }

    auto vkCmdPushDataEXT = device.vkCmdPushDataEXT;

    uint32_t heapIndices[MaxBindings] = {};
    pushDescriptors.pushHeap(impl, heapIndices, *pb, *lay, bindings);

    VkPushDataInfoEXT pushDataInfo = {VK_STRUCTURE_TYPE_PUSH_DATA_INFO_EXT};
    pushDataInfo.offset       = pb->size;
    pushDataInfo.data.address = heapIndices;
    pushDataInfo.data.size    = sizeof(uint32_t)*lay->size();
    vkCmdPushDataEXT(impl, &pushDataInfo);
    if(st==PipelineStage::S_Graphics)
      bindings.dirtyGraphics &= ~lay->active; else
      bindings.dirtyCompute  &= ~lay->active;
    return;
    }

  auto& boundSet       = (st==PipelineStage::S_Graphics) ? boundDrawSet       : boundCompSet;
  auto& boundSetLayout = (st==PipelineStage::S_Graphics) ? boundDrawSetLayout : boundCompSetLayout;
  const auto boundLay  = (st==PipelineStage::S_Graphics) ? boundDrawLayout    : boundCompLayout;

  if(usePush) {
    const bool sameLayout = (boundLay==pLay);
    const uint32_t dirty  = (st==PipelineStage::S_Graphics) ? bindings.dirtyGraphics : bindings.dirtyCompute;
    const uint32_t mask   = sameLayout ? (dirty & lay->active) : lay->active;
    if(mask!=0)
      pushDescriptors.pushDirect(impl, bindPoint, pLay, *lay, bindings, mask);
    boundSet       = VK_NULL_HANDLE;
    boundSetLayout = VK_NULL_HANDLE;
    } else if(split) {
    const auto dset = device.descPool.allocSplit(*pb, *lay, bindings);
    pLay = dset.pLay;
    vkCmdBindDescriptorSets(impl, bindPoint, pLay, 0, 2, dset.sets, 0, nullptr);
    boundSet       = VK_NULL_HANDLE;
    boundSetLayout = VK_NULL_HANDLE;
    } else if(lay->isUpdateAfterBind()) {
    VkDescriptorSetLayout resolvedDLay = VK_NULL_HANDLE;
    VkPipelineLayout      resolvedPLay = VK_NULL_HANDLE;
    device.descPool.resolveBindlessLayout(*pb, *lay, bindings, bindlessCache, resolvedDLay, resolvedPLay);
    pLay = resolvedPLay;
    const uint32_t dirty = (st==PipelineStage::S_Graphics) ? bindings.dirtyGraphics : bindings.dirtyCompute;
    const bool reuseSet  = (boundSet!=VK_NULL_HANDLE && boundSetLayout==resolvedDLay &&
                            boundLay==resolvedPLay && (dirty & lay->active)==0);
    if(!reuseSet) {
      VkDescriptorSet targetSet = VK_NULL_HANDLE;
      if(vkEncodeBatchEnabled()) {
        const uint64_t curEpoch = device.descPool.epoch.load(std::memory_order_acquire);
        if(bindlessL1Epoch!=curEpoch)
          clearBindlessL1(curEpoch);
        const uint32_t active = lay->active;
        const uint64_t h      = VPoolCache::hashBindless(resolvedDLay, bindings, active);
        targetSet = lookupBindlessL1(resolvedDLay, active, h);
        if(targetSet==VK_NULL_HANDLE) {
          auto dset = device.descPool.allocBindlessWithLayout(resolvedDLay, resolvedPLay, *lay, bindings, h);
          targetSet = dset.set;
          const uint64_t postEpoch = device.descPool.epoch.load(std::memory_order_acquire);
          if(postEpoch!=bindlessL1Epoch)
            clearBindlessL1(postEpoch);
          storeBindlessL1(resolvedDLay, active, h, targetSet);
          }
        } else {
        auto dset = device.descPool.allocBindlessWithLayout(resolvedDLay, resolvedPLay, *lay, bindings);
        targetSet = dset.set;
        }
      if(boundSet!=targetSet || boundLay!=resolvedPLay)
        vkCmdBindDescriptorSets(impl, bindPoint, resolvedPLay, 0, 1, &targetSet, 0, nullptr);
      boundSet       = targetSet;
      boundSetLayout = resolvedDLay;
      }
    } else {
    auto dset = pushDescriptors.push(dLay, *lay, bindings);
    vkCmdBindDescriptorSets(impl, bindPoint,
                            pLay, 0, 1,
                            &dset, 0, nullptr);
    boundSet       = VK_NULL_HANDLE;
    boundSetLayout = VK_NULL_HANDLE;
    }

  if(st==PipelineStage::S_Graphics) {
    if(boundDrawPipeline==VK_NULL_HANDLE || boundDrawLayout!=pLay) {
      auto& pso  = *curDrawPipeline;
      auto  rp   = (passRp!=nullptr ? passRp->pass : VK_NULL_HANDLE);
      auto  inst = pso.instance(passDyn, rp, pLay, vboStride, split);
      vkCmdBindPipeline(impl, bindPoint, inst);
      boundDrawPipeline = inst;
      if(boundDrawLayout!=pLay)
        pushData.durty = true;
      boundDrawLayout = pLay;
      }
    splitDescriptors        = split;
    bindings.dirtyGraphics &= ~lay->active;
    }
  else if(st==PipelineStage::S_Compute) {
    if(boundCompPipeline==VK_NULL_HANDLE || boundCompLayout!=pLay) {
      auto& pso  = *curCompPipeline;
      auto  inst = pso.instance(pLay);
      vkCmdBindPipeline(impl, bindPoint, inst);
      boundCompPipeline = inst;
      if(boundCompLayout!=pLay)
        pushData.durty = true;
      boundCompLayout = pLay;
      }
    bindings.dirtyCompute &= ~lay->active;
    }
  }

void VCommandBuffer::implSetPushData(const PipelineStage st) {
  const ShaderReflection::PushBlock* pb   = nullptr;
  VkPipelineLayout                   pLay = VK_NULL_HANDLE;
  switch(st) {
    case PipelineStage::S_Graphics:
      pb   = &curDrawPipeline->pb;
      pLay = boundDrawLayout;
      break;
    case PipelineStage::S_Compute:
      pb   = &curCompPipeline->pb;
      pLay = boundCompLayout;
      break;
    default:
      return;
    }

  if(pb->size==0)
    return;
  if(!pushData.durty && pushLayout==pLay)
    return;
  pushData.durty = false;

  assert(pb->size<=pushData.size);
  if(device.props.hasDescriptorHeap) {
    auto vkCmdPushDataEXT = device.vkCmdPushDataEXT;

    VkPushDataInfoEXT pushDataInfo = {VK_STRUCTURE_TYPE_PUSH_DATA_INFO_EXT};
    pushDataInfo.offset       = 0;
    pushDataInfo.data.address = pushData.data;
    pushDataInfo.data.size    = uint32_t(pb->size);
    vkCmdPushDataEXT(impl, &pushDataInfo);
    } else {
    auto stages = nativeFormat(pb->stage);
    vkCmdPushConstants(impl, pLay, stages, 0, uint32_t(pb->size), pushData.data);
    pushLayout = pLay;
    }
  }

void VCommandBuffer::setBinding(size_t id, AbstractGraphicsApi::Texture *tex, uint32_t mipLevel, const ComponentMapping& map, const Sampler &smp) {
  const uint32_t bit = 1u << id;
  if(bindings.data[id]==tex && bindings.offset[id]==mipLevel &&
     bindings.map[id]==map && bindings.smp[id]==smp &&
     (bindings.array & bit)==0)
    return;
  bindings.data  [id]    = tex;
  bindings.smp   [id]    = smp;
  bindings.map   [id]    = map;
  bindings.offset[id]    = mipLevel;
  bindings.array        &= ~bit;
  bindings.dirtyGraphics |= bit;
  bindings.dirtyCompute  |= bit;
  bindings.syncedRead    &= ~bit;
  bindings.syncedWrite   &= ~bit;
  }

void VCommandBuffer::setBinding(size_t id, AbstractGraphicsApi::Buffer *buf, size_t offset) {
  const uint32_t bit = 1u << id;
  const uint32_t off = uint32_t(offset);
  if(bindings.data[id]==buf && bindings.offset[id]==off && (bindings.array & bit)==0)
    return;
  bindings.data  [id]    = buf;
  bindings.offset[id]    = off;
  bindings.array        &= ~bit;
  bindings.dirtyGraphics |= bit;
  bindings.dirtyCompute  |= bit;
  bindings.syncedRead    &= ~bit;
  bindings.syncedWrite   &= ~bit;
  }

void VCommandBuffer::setBinding(size_t id, AbstractGraphicsApi::DescArray *arr) {
  const uint32_t bit = 1u << id;
  if(bindings.data[id]==arr && (bindings.array & bit)!=0)
    return;
  bindings.data[id]      = arr;
  bindings.array        |= bit;
  bindings.dirtyGraphics |= bit;
  bindings.dirtyCompute  |= bit;
  bindings.syncedRead    &= ~bit;
  bindings.syncedWrite   &= ~bit;
  }

void VCommandBuffer::setBinding(size_t id, AbstractGraphicsApi::AccelerationStructure* tlas) {
  const uint32_t bit = 1u << id;
  if(bindings.data[id]==tlas && (bindings.array & bit)==0)
    return;
  bindings.data[id]      = tlas;
  bindings.array        &= ~bit;
  bindings.dirtyGraphics |= bit;
  bindings.dirtyCompute  |= bit;
  bindings.syncedRead    &= ~bit;
  bindings.syncedWrite   &= ~bit;
  }

void VCommandBuffer::setBinding(size_t id, const Sampler &smp) {
  const uint32_t bit = 1u << id;
  if(bindings.smp[id]==smp && (bindings.array & bit)==0)
    return;
  bindings.smp[id]       = smp;
  bindings.array        &= ~bit;
  bindings.dirtyGraphics |= bit;
  bindings.dirtyCompute  |= bit;
  bindings.syncedRead    &= ~bit;
  bindings.syncedWrite   &= ~bit;
  }

void VCommandBuffer::draw(const AbstractGraphicsApi::Buffer* ivbo, size_t stride, size_t voffset, size_t vsize,
                          size_t firstInstance, size_t instanceCount) {
  const VBuffer* vbo=reinterpret_cast<const VBuffer*>(ivbo);
  if(T_LIKELY(vbo!=nullptr)) {
    bindVbo(*vbo,stride);
    }
  implSetUniforms(PipelineStage::S_Graphics);
  implSetPushData(PipelineStage::S_Graphics);
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  profileDraw();
#endif
  vkCmdDraw(impl, uint32_t(vsize), uint32_t(instanceCount), uint32_t(voffset), uint32_t(firstInstance));
  }

void VCommandBuffer::drawIndexed(const AbstractGraphicsApi::Buffer* ivbo, size_t stride, size_t voffset,
                                 const AbstractGraphicsApi::Buffer& iibo, Detail::IndexClass cls,
                                 size_t ioffset, size_t isize, size_t firstInstance, size_t instanceCount) {
  const VBuffer* vbo = reinterpret_cast<const VBuffer*>(ivbo);
  const VBuffer& ibo = reinterpret_cast<const VBuffer&>(iibo);
  if(T_LIKELY(vbo!=nullptr)) {
    bindVbo(*vbo,stride);
    }
  if(curIbo!=ibo.impl || curIboCls!=cls) {
    vkCmdBindIndexBuffer(impl, ibo.impl, 0, nativeFormat(cls));
    curIbo    = ibo.impl;
    curIboCls = cls;
    }
  implSetUniforms(PipelineStage::S_Graphics);
  implSetPushData(PipelineStage::S_Graphics);
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  profileDraw();
#endif
  vkCmdDrawIndexed    (impl, uint32_t(isize), uint32_t(instanceCount), uint32_t(ioffset), int32_t(voffset), uint32_t(firstInstance));
  }

void VCommandBuffer::drawIndirect(const AbstractGraphicsApi::Buffer& indirect, size_t offset) {
  const VBuffer& ind = reinterpret_cast<const VBuffer&>(indirect);

  // block future writers
  resState.onUavUsage(ind.nonUniqId, NonUniqResId::I_None, PipelineStage::S_Indirect);
  implSetUniforms(PipelineStage::S_Graphics);
  implSetPushData(PipelineStage::S_Graphics);
  //resState.flush(*this);
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  profileDraw();
#endif
  vkCmdDrawIndirect(impl, ind.impl, VkDeviceSize(offset), 1, 0);
  }

void VCommandBuffer::drawIndexedIndirect(const AbstractGraphicsApi::Buffer& iibo, Detail::IndexClass cls,
                                         const AbstractGraphicsApi::Buffer& indirect, size_t offset) {
  const VBuffer& ibo = reinterpret_cast<const VBuffer&>(iibo);
  const VBuffer& ind = reinterpret_cast<const VBuffer&>(indirect);

  resState.onUavUsage(ind.nonUniqId, NonUniqResId::I_None, PipelineStage::S_Indirect);
  if(curIbo!=ibo.impl || curIboCls!=cls) {
    vkCmdBindIndexBuffer(impl, ibo.impl, 0, nativeFormat(cls));
    curIbo    = ibo.impl;
    curIboCls = cls;
    }
  implSetUniforms(PipelineStage::S_Graphics);
  implSetPushData(PipelineStage::S_Graphics);
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  profileDraw();
#endif
  vkCmdDrawIndexedIndirect(impl, ind.impl, VkDeviceSize(offset), 1, sizeof(DrawIndexedIndirectCommand));
  }

void VCommandBuffer::dispatchMesh(size_t x, size_t y, size_t z) {
  implSetUniforms(PipelineStage::S_Graphics);
  implSetPushData(PipelineStage::S_Graphics);
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  profileDraw();
#endif
  device.vkCmdDrawMeshTasks(impl, uint32_t(x), uint32_t(y), uint32_t(z));
  }

void VCommandBuffer::dispatchMeshIndirect(const AbstractGraphicsApi::Buffer& indirect, size_t offset) {
  const VBuffer& ind = reinterpret_cast<const VBuffer&>(indirect);

  // block future writers
  resState.onUavUsage(ind.nonUniqId, NonUniqResId::I_None, PipelineStage::S_Indirect);
  implSetUniforms(PipelineStage::S_Graphics);
  implSetPushData(PipelineStage::S_Graphics);
  //resState.flush(*this);
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  profileDraw();
#endif
  device.vkCmdDrawMeshTasksIndirect(impl, ind.impl, VkDeviceSize(offset), 1, 0);
  }

void VCommandBuffer::bindVbo(const VBuffer& vbo, size_t stride) {
  if(curVbo!=vbo.impl) {
    VkBuffer     buffers[1] = {vbo.impl};
    VkDeviceSize offsets[1] = {0};
    vkCmdBindVertexBuffers(impl, 0, 1, buffers, offsets);
    curVbo = vbo.impl;
    }
  if(T_UNLIKELY(vboStride!=stride)) {
    vboStride         = stride;
    boundDrawPipeline = VK_NULL_HANDLE;
    }
  }

void VCommandBuffer::setViewport(const Tempest::Rect &r) {
  VkViewport viewPort = {};
  viewPort.x        = float(r.x);
  viewPort.y        = float(r.y);
  viewPort.width    = float(r.w);
  viewPort.height   = float(r.h);
  viewPort.minDepth = 0;
  viewPort.maxDepth = 1;

  vkCmdSetViewport(impl,0,1,&viewPort);
  }

void VCommandBuffer::setScissor(const Rect& r) {
  VkRect2D scissor = {};
  scissor.offset = {r.x, r.y};
  scissor.extent = {uint32_t(r.w), uint32_t(r.h)};
  vkCmdSetScissor(impl,0,1,&scissor);
  }

void VCommandBuffer::setDebugMarker(std::string_view tag) {
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  profileRegion(tag);
#endif
  if(!device.props.hasDebugMarker)
    return;
  if(isDbgRegion) {
    device.vkCmdDebugMarkerEnd(impl);
    isDbgRegion = false;
    }

  if(!tag.empty()) {
    char buf[128] = {};
    std::snprintf(buf, sizeof(buf), "%.*s", int(tag.size()), tag.data());
    VkDebugMarkerMarkerInfoEXT info = {};
    info.sType       = VK_STRUCTURE_TYPE_DEBUG_MARKER_MARKER_INFO_EXT;
    info.pMarkerName = buf;
    device.vkCmdDebugMarkerBegin(impl, &info);
    isDbgRegion = true;
    }
  }

void VCommandBuffer::copy(AbstractGraphicsApi::Buffer& dstBuf, size_t offsetDest, const AbstractGraphicsApi::Buffer &srcBuf, size_t offsetSrc, size_t size) {
  auto& src = reinterpret_cast<const VBuffer&>(srcBuf);
  auto& dst = reinterpret_cast<VBuffer&>(dstBuf);

  resState.onTranferUsage(src.nonUniqId, dst.nonUniqId, dst.isHostVisible());
  resState.flush(*this);

  VkBufferCopy copyRegion = {};
  copyRegion.dstOffset = offsetDest;
  copyRegion.srcOffset = offsetSrc;
  copyRegion.size      = size;
  vkCmdCopyBuffer(impl, src.impl, dst.impl, 1, &copyRegion);
  }

void VCommandBuffer::copy(AbstractGraphicsApi::Buffer& dstBuf, size_t offsetDest, const void* src, size_t size) {
  auto& dst    = reinterpret_cast<VBuffer&>(dstBuf);
  auto  srcBuf = reinterpret_cast<const uint8_t*>(src);

  resState.onTranferUsage(NonUniqResId::I_None, dst.nonUniqId, dst.isHostVisible());
  resState.flush(*this);

  size_t maxSz = 0x10000;
  while(size>maxSz) {
    vkCmdUpdateBuffer(impl,dst.impl,offsetDest,maxSz,srcBuf);
    offsetDest += maxSz;
    srcBuf     += maxSz;
    size       -= maxSz;
    }
  vkCmdUpdateBuffer(impl,dst.impl,offsetDest,size,srcBuf);
  }

void VCommandBuffer::fill(AbstractGraphicsApi::Texture& dstTex, uint32_t val) {
  auto& dst = reinterpret_cast<VTexture&>(dstTex);

  assert(dst.nonUniqId != NonUniqResId::I_None);

  const auto resLay = dst.isStorageImage ? ResourceLayout::Default : ResourceLayout::TransferDst;
  resState.setLayout(dst, resLay, ResourceState::AllMips, true);
  resState.onTranferUsage(NonUniqResId::I_None, dst.nonUniqId, false);
  resState.flush(*this);

  VkClearColorValue v = {};
  v.uint32[0] = val;
  v.uint32[1] = val;
  v.uint32[2] = val;
  v.uint32[3] = val;

  VkImageSubresourceRange rgn = {};
  rgn.aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT;
  rgn.baseArrayLayer = 0;
  rgn.baseMipLevel   = 0;
  rgn.levelCount     = VK_REMAINING_MIP_LEVELS;
  rgn.layerCount     = VK_REMAINING_ARRAY_LAYERS;

  const VkImageLayout layout = dst.isStorageImage ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  vkCmdClearColorImage(impl, dst.impl, layout, &v, 1, &rgn);

  if(!dst.isStorageImage)
    resState.setLayout(dst, ResourceLayout::Default, ResourceState::AllMips);
  }

void VCommandBuffer::fill(AbstractGraphicsApi::Buffer& dstBuf, size_t offsetDest, uint32_t val, size_t size) {
  auto& dst = reinterpret_cast<VBuffer&>(dstBuf);

  resState.onTranferUsage(NonUniqResId::I_None, dst.nonUniqId, dst.isHostVisible());
  resState.flush(*this);

  vkCmdFillBuffer(impl,dst.impl,offsetDest,size,val);
  }

void VCommandBuffer::copy(AbstractGraphicsApi::Texture& dstTex, size_t width, size_t height, size_t mip,
                          const AbstractGraphicsApi::Buffer& srcBuf, size_t offset) {
  auto& src = reinterpret_cast<const VBuffer&>(srcBuf);
  auto& dst = reinterpret_cast<VTexture&>(dstTex);

  assert(dst.nonUniqId != NonUniqResId::I_None);

  VkBufferImageCopy region = {};
  region.bufferOffset      = offset;
  region.bufferRowLength   = 0;
  region.bufferImageHeight = 0;
  region.imageSubresource.aspectMask = nativeIsDepthFormat(dst.format) ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
  region.imageSubresource.mipLevel = uint32_t(mip);
  region.imageSubresource.baseArrayLayer = 0;
  region.imageSubresource.layerCount = 1;
  region.imageOffset = {0, 0, 0};
  region.imageExtent = {
      uint32_t(width),
      uint32_t(height),
      1
      };

  const auto resLay = dst.isStorageImage ? ResourceLayout::Default : ResourceLayout::TransferDst;
  resState.setLayout(dst, resLay, uint32_t(mip), true);
  resState.onTranferUsage(src.nonUniqId, dst.nonUniqId, false);
  resState.flush(*this);

  const VkImageLayout layout = dst.isStorageImage ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  vkCmdCopyBufferToImage(impl, src.impl, dst.impl, layout, 1, &region);

  if(!dst.isStorageImage)
    resState.setLayout(dst, ResourceLayout::Default, uint32_t(mip));
  }

void VCommandBuffer::copy(AbstractGraphicsApi::Buffer& dstBuf, size_t offset,
                          AbstractGraphicsApi::Texture& srcTex, uint32_t width, uint32_t height, uint32_t mip) {
  auto& dst = reinterpret_cast<VBuffer&>(dstBuf);
  auto& src = reinterpret_cast<VTexture&>(srcTex);

  VkBufferImageCopy region={};
  region.bufferOffset      = offset;
  region.bufferRowLength   = 0;
  region.bufferImageHeight = 0;
  region.imageSubresource.aspectMask = nativeIsDepthFormat(src.format) ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
  region.imageSubresource.mipLevel = uint32_t(mip);
  region.imageSubresource.baseArrayLayer = 0;
  region.imageSubresource.layerCount = 1;
  region.imageOffset = {0, 0, 0};
  region.imageExtent = {
      uint32_t(width),
      uint32_t(height),
      1
      };

  if(!src.isStorageImage)
    resState.setLayout(src, ResourceLayout::TransferSrc, mip);
  resState.onTranferUsage(src.nonUniqId, dst.nonUniqId, dst.isHostVisible());
  resState.flush(*this);

  const VkImageLayout layout = src.isStorageImage ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  vkCmdCopyImageToBuffer(impl, src.impl, layout, dst.impl, 1, &region);

  if(!src.isStorageImage)
    resState.setLayout(src, ResourceLayout::Default, mip);
  }

void VCommandBuffer::blit(AbstractGraphicsApi::Texture& srcTex, uint32_t srcW, uint32_t srcH, uint32_t srcMip,
                          AbstractGraphicsApi::Texture& dstTex, uint32_t dstW, uint32_t dstH, uint32_t dstMip) {
  auto& src = reinterpret_cast<VTexture&>(srcTex);
  auto& dst = reinterpret_cast<VTexture&>(dstTex);

  // blit is not guarantied by spec for depth
  assert(!nativeIsDepthFormat(src.format));
  assert(!nativeIsDepthFormat(dst.format));

  // Check if image format supports linear blitting
  VkFormatProperties formatProperties;
  vkGetPhysicalDeviceFormatProperties(device.physicalDevice, src.format, &formatProperties);

  VkFilter filter = VK_FILTER_LINEAR;
  if(0==(formatProperties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT)) {
    filter = VK_FILTER_NEAREST;
    }

  VkImageBlit blit = {};
  blit.srcOffsets[0] = {0, 0, 0};
  blit.srcOffsets[1] = {int32_t(srcW), int32_t(srcH), 1};
  blit.srcSubresource.aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT;
  blit.srcSubresource.mipLevel       = srcMip;
  blit.srcSubresource.baseArrayLayer = 0;
  blit.srcSubresource.layerCount     = 1;
  blit.dstOffsets[0] = {0, 0, 0};
  blit.dstOffsets[1] = {int32_t(dstW), int32_t(dstH), 1 };
  blit.dstSubresource.aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT;
  blit.dstSubresource.mipLevel       = dstMip;
  blit.dstSubresource.baseArrayLayer = 0;
  blit.dstSubresource.layerCount     = 1;

  vkCmdBlitImage(impl,
                 src.impl, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                 dst.impl, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                 1, &blit,
                 filter);
  }

#if defined(TEMPEST_BUILD_DLSS)
void VCommandBuffer::upscaleTemporal(AbstractGraphicsApi::Texture& color, AbstractGraphicsApi::Texture& depth,
                                     AbstractGraphicsApi::Texture& motion, AbstractGraphicsApi::Texture& dst,
                                     const TemporalUpscaleDesc& desc, AbstractGraphicsApi::Texture* /*reactive*/) {
  if(device.dlss==nullptr)
    throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension);

  auto& c = reinterpret_cast<VTexture&>(color);
  auto& z = reinterpret_cast<VTexture&>(depth);
  auto& m = reinterpret_cast<VTexture&>(motion);
  auto& d = reinterpret_cast<VTexture&>(dst);

  // as dispatch(): it is a compute pass that reads three images and writes one
  resState.onUavUsage(c.nonUniqId|z.nonUniqId|m.nonUniqId, d.nonUniqId, PipelineStage::S_Compute);
  resState.flush(*this);
  const bool done = device.dlss->evaluate(*this,impl,c,z,m,d,desc);

  // NGX has bound a pipeline and descriptors of its own: go on in a command buffer where nothing is bound
  newChunk();
  state = Idle;
  if(done)
    return;

  // DLSS failed in the middle of a game (the reason is in the log): a plain enlarged frame rather than a stop
  resState.onTranferUsage(c.nonUniqId, d.nonUniqId, false);
  resState.setLayout(color, ResourceLayout::TransferSrc, 0);
  resState.setLayout(dst,   ResourceLayout::TransferDst, 0, true);
  resState.flush(*this);
  blit(color,desc.inputW,desc.inputH,0, dst,desc.outputW,desc.outputH,0);
  resState.setLayout(color, ResourceLayout::Default, 0);
  resState.setLayout(dst,   ResourceLayout::Default, 0);
  }
#endif

void VCommandBuffer::buildBlas(VkAccelerationStructureKHR dest, AbstractGraphicsApi::Buffer& bbo,
                               AbstractGraphicsApi::BlasBuildCtx& rtctx, AbstractGraphicsApi::Buffer& scratch) {
  auto& ctx = reinterpret_cast<VBlasBuildCtx&>(rtctx);

  // Vertex and index transfers can precede this build in the same submission.
  resState.onUavUsage(ctx.inputs, reinterpret_cast<const VBuffer&>(bbo).nonUniqId, PipelineStage::S_RtAs);
  resState.flush(*this);

  VkAccelerationStructureBuildRangeInfoKHR* pbuildRangeInfo = ctx.ranges.data();
  auto buildGeometryInfo = ctx.buildCmd(device, dest, &reinterpret_cast<VBuffer&>(scratch));
  device.vkCmdBuildAccelerationStructures(impl, 1, &buildGeometryInfo, &pbuildRangeInfo);
  }

void VCommandBuffer::buildTlas(AbstractGraphicsApi::AccelerationStructure& as, const AbstractGraphicsApi::Buffer* instances, size_t count) {
  auto& tlas = reinterpret_cast<VTopAccelerationStructure&>(as);
  assert(count<=tlas.capacity);
  buildTlas(tlas.impl, tlas.data, instances, uint32_t(count), tlas.scratch);
  // Work is recorded: a render pass begins a chunk of its own, and its barriers go ahead of it, after the build
  if(state==Idle)
    state = Compute;
  }

void VCommandBuffer::buildTlas(VkAccelerationStructureKHR dest,
                               AbstractGraphicsApi::Buffer& tbo,
                               const AbstractGraphicsApi::Buffer* instances, uint32_t numInstances,
                               AbstractGraphicsApi::Buffer& scratch) {
  VkAccelerationStructureGeometryInstancesDataKHR geometryInstancesData = {};
  geometryInstancesData.sType                 = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
  geometryInstancesData.pNext                 = NULL;
  geometryInstancesData.arrayOfPointers       = VK_FALSE;
  if(numInstances>0 && instances!=nullptr)
    geometryInstancesData.data.deviceAddress  = reinterpret_cast<const VBuffer*>(instances)->toDeviceAddress(device);

  VkAccelerationStructureGeometryKHR geometry = {};
  geometry.sType                              = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
  geometry.pNext                              = nullptr;
  geometry.geometryType                       = VK_GEOMETRY_TYPE_INSTANCES_KHR;
  geometry.geometry.instances                 = geometryInstancesData;
  geometry.flags                              = 0;

  VkAccelerationStructureBuildGeometryInfoKHR buildGeometryInfo = {};
  buildGeometryInfo.sType                     = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
  buildGeometryInfo.pNext                     = nullptr;
  buildGeometryInfo.type                      = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
  buildGeometryInfo.flags                     = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR | VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR;
  buildGeometryInfo.mode                      = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
  buildGeometryInfo.srcAccelerationStructure  = VK_NULL_HANDLE;
  buildGeometryInfo.dstAccelerationStructure  = dest;
  buildGeometryInfo.geometryCount             = 1;
  buildGeometryInfo.pGeometries               = &geometry;
  buildGeometryInfo.ppGeometries              = nullptr;
  buildGeometryInfo.scratchData.deviceAddress = reinterpret_cast<const VBuffer&>(scratch).toDeviceAddress(device);

  VkAccelerationStructureBuildRangeInfoKHR buildRangeInfo = {};
  buildRangeInfo.primitiveCount               = numInstances;
  buildRangeInfo.primitiveOffset              = 0;
  buildRangeInfo.firstVertex                  = 0;
  buildRangeInfo.transformOffset              = 0;

  // Wait for the writers of the instances and for the readers of the structure and its scratch: one id covers both,
  // the scratch belongs to this structure alone. A ray query that binds the structure later waits for this build.
  const NonUniqResId read = instances!=nullptr ? reinterpret_cast<const VBuffer*>(instances)->nonUniqId : NonUniqResId::I_None;
  resState.onUavUsage(read, reinterpret_cast<const VBuffer&>(tbo).nonUniqId, PipelineStage::S_RtAs);
  resState.flush(*this);

  VkAccelerationStructureBuildRangeInfoKHR* pbuildRangeInfo = &buildRangeInfo;
  device.vkCmdBuildAccelerationStructures(impl, 1, &buildGeometryInfo, &pbuildRangeInfo);
  }

void VCommandBuffer::generateMipmap(AbstractGraphicsApi::Texture& img,
                                    uint32_t texWidth, uint32_t texHeight, uint32_t mipLevels) {
  if(mipLevels==1)
    return;

  auto& image = reinterpret_cast<VTexture&>(img);
  assert(image.nonUniqId!=NonUniqResId::I_None);

  // Check if image format supports linear blitting
  VkFormatProperties formatProperties;
  vkGetPhysicalDeviceFormatProperties(device.physicalDevice, image.format, &formatProperties);

  if(!(formatProperties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT))
    throw std::runtime_error("texture image format does not support linear blitting!");

  int32_t w = int32_t(texWidth);
  int32_t h = int32_t(texHeight);

  for(uint32_t i=1; i<mipLevels; ++i) {
    const int mw = (w==1 ? 1 : w/2);
    const int mh = (h==1 ? 1 : h/2);

    resState.onTranferUsage(image.nonUniqId, image.nonUniqId, false);
    resState.setLayout(img, ResourceLayout::TransferDst, i+0, true);
    resState.setLayout(img, ResourceLayout::TransferSrc, i-1);
    resState.flush(*this);

    blit(img,  w, h, i-1,
         img, mw,mh, i);

    w = mw;
    h = mh;
    }
  resState.setLayout(img, ResourceLayout::Default, ResourceState::AllMips);
  }

void VCommandBuffer::bless(AbstractGraphicsApi::Texture& img, ResourceLayout layout) {
  AbstractGraphicsApi::BarrierDesc desc = {};
  desc.texture = &reinterpret_cast<VTexture&>(img);
  desc.mip     = 0xFFFFFFFF;
  desc.prev    = ResourceLayout::None;
  desc.next    = layout;
  desc.discard = true;

  AbstractGraphicsApi::SyncDesc sync;
  sync.prev = SyncStage::None;
  sync.next = SyncStage::TransferDst; // resource expected to be initialized by transfer command
  barrier(sync, &desc, 1);

  resState.forceLayout(img, layout);
  }

void VCommandBuffer::barrier(const AbstractGraphicsApi::SyncDesc& s, const AbstractGraphicsApi::BarrierDesc* desc, size_t cnt) {
  auto cmd = impl;
  if(state==RenderPass) {
    if(chunks.size()==0) {
      VkCommandBuffer cmdBuf = allocChunk();

      VkCommandBufferBeginInfo beginInfo = {};
      beginInfo.sType            = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
      beginInfo.flags            = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
      beginInfo.pInheritanceInfo = nullptr;
      vkAssert(vkBeginCommandBuffer(cmdBuf,&beginInfo));

      Chunk ch;
      ch.impl = cmdBuf;
      chunks.push(ch);
      }
    cmd = chunks.last().impl;
    }

  if(device.vkCmdPipelineBarrier2!=nullptr) {
    VkPipelineStageFlags2KHR srcStageMask  = 0;
    VkAccessFlags2KHR        srcAccessMask = 0;
    VkPipelineStageFlags2KHR dstStageMask  = 0;
    VkAccessFlags2KHR        dstAccessMask = 0;
    toStage2(device, srcStageMask, srcAccessMask, s.prev, computeOnly);
    toStage2(device, dstStageMask, dstAccessMask, s.next, computeOnly);

    VkImageMemoryBarrier2KHR imgBarrier[MaxBarriers];
    uint32_t                 imgCount = 0;
    VkMemoryBarrier2KHR      memBarrier = {};
    uint32_t                 memCount = 0;

    if(s.prev!=SyncStage::None && s.next!=SyncStage::None &&
       (srcStageMask!=VK_PIPELINE_STAGE_2_NONE_KHR || dstStageMask!=VK_PIPELINE_STAGE_2_NONE_KHR)) {
      memBarrier.sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2_KHR;
      memBarrier.srcStageMask  = srcStageMask;
      memBarrier.srcAccessMask = srcAccessMask;
      memBarrier.dstStageMask  = dstStageMask;
      memBarrier.dstAccessMask = dstAccessMask;
      memCount = 1;
      }

    for(size_t i=0; i<cnt; ++i) {
      auto& b  = desc[i];
      auto* tx = reinterpret_cast<const VTexture*>(b.texture);
      auto& bx = imgBarrier[imgCount];
      auto* pr = imgCount>0 ? &imgBarrier[imgCount-1] : nullptr;
      ++imgCount;

      bx                       = {};
      bx.sType                 = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2_KHR;
      bx.srcStageMask          = srcStageMask;
      bx.srcAccessMask         = srcAccessMask;
      bx.dstStageMask          = dstStageMask;
      bx.dstAccessMask         = dstAccessMask;
      bx.srcQueueFamilyIndex   = VK_QUEUE_FAMILY_IGNORED;
      bx.dstQueueFamilyIndex   = VK_QUEUE_FAMILY_IGNORED;
      bx.image                 = toVkResource(b);
      bx.oldLayout             = toLayout(b.prev, tx);
      bx.newLayout             = toLayout(b.next, tx);
      finalizeImageBarrier(bx, b);

      if(bx.oldLayout==bx.newLayout) {
        --imgCount;
        continue;
        }

      if(pr!=nullptr && pr->image==bx.image &&
         pr->oldLayout==bx.oldLayout && pr->newLayout==bx.newLayout &&
         pr->subresourceRange.levelCount!=VK_REMAINING_MIP_LEVELS &&
         bx.subresourceRange.levelCount!=VK_REMAINING_MIP_LEVELS &&
         pr->subresourceRange.baseMipLevel+pr->subresourceRange.levelCount == bx.subresourceRange.baseMipLevel) {
        auto tmp = *pr;
        tmp.subresourceRange.baseMipLevel = bx.subresourceRange.baseMipLevel;
        tmp.subresourceRange.levelCount   = bx.subresourceRange.levelCount;
        if(std::memcmp(&tmp, &bx, sizeof(tmp))==0) {
          pr->subresourceRange.levelCount += bx.subresourceRange.levelCount;
          pr->srcAccessMask |= srcAccessMask;
          pr->dstAccessMask |= dstAccessMask;
          --imgCount;
          }
        }
      }

    if(memCount==0 && imgCount==0)
      return;
    VkDependencyInfoKHR dep = {};
    dep.sType                    = VK_STRUCTURE_TYPE_DEPENDENCY_INFO_KHR;
    dep.memoryBarrierCount       = memCount;
    dep.pMemoryBarriers          = &memBarrier;
    dep.imageMemoryBarrierCount  = imgCount;
    dep.pImageMemoryBarriers     = imgBarrier;
    device.vkCmdPipelineBarrier2(cmd, &dep);
    return;
    }

  VkPipelineStageFlags srcStageMask  = 0;
  VkAccessFlags        srcAccessMask = 0;
  VkPipelineStageFlags dstStageMask  = 0;
  VkAccessFlags        dstAccessMask = 0;
  toStage(device, srcStageMask, srcAccessMask, s.prev, true,  computeOnly);
  toStage(device, dstStageMask, dstAccessMask, s.next, false, computeOnly);

  VkImageMemoryBarrier  imgBarrier[MaxBarriers];
  uint32_t              imgCount = 0;
  VkMemoryBarrier       memBarrier = {};
  uint32_t              memCount = 0;

  if(s.prev!=SyncStage::None && s.next!=SyncStage::None) {
    memBarrier.sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    memBarrier.srcAccessMask = srcAccessMask;
    memBarrier.dstAccessMask = dstAccessMask;
    memCount = 1;
    }

  for(size_t i=0; i<cnt; ++i) {
    auto& b = desc[i];

    auto* tx = reinterpret_cast<const VTexture*>(b.texture);
    auto& bx = imgBarrier[imgCount];
    auto* pr = imgCount>0 ? &imgBarrier[imgCount-1] : nullptr;
    ++imgCount;

    bx                       = {};
    bx.sType                 = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    bx.srcQueueFamilyIndex   = VK_QUEUE_FAMILY_IGNORED;
    bx.dstQueueFamilyIndex   = VK_QUEUE_FAMILY_IGNORED;
    bx.image                 = toVkResource(b);
    bx.srcAccessMask         = srcAccessMask;
    bx.dstAccessMask         = dstAccessMask;
    bx.oldLayout             = toLayout(b.prev, tx);
    bx.newLayout             = toLayout(b.next, tx);
    finalizeImageBarrier(bx,b);

    if(bx.oldLayout==bx.newLayout) {
      --imgCount;
      continue;
      }

    // merge consecutive barriers for same resource and different mips
    if(pr!=nullptr && pr->image==bx.image &&
       pr->oldLayout==bx.oldLayout && pr->newLayout==bx.newLayout &&
       pr->subresourceRange.levelCount!=VK_REMAINING_MIP_LEVELS &&
       bx.subresourceRange.levelCount!=VK_REMAINING_MIP_LEVELS &&
       pr->subresourceRange.baseMipLevel+pr->subresourceRange.levelCount == bx.subresourceRange.baseMipLevel) {
      auto tmp = *pr;
      tmp.subresourceRange.baseMipLevel = bx.subresourceRange.baseMipLevel;
      tmp.subresourceRange.levelCount   = bx.subresourceRange.levelCount;
      if(std::memcmp(&tmp, &bx, sizeof(tmp))==0) {
        pr->subresourceRange.levelCount += bx.subresourceRange.levelCount;
        pr->srcAccessMask |= srcAccessMask;
        pr->dstAccessMask |= dstAccessMask;
        --imgCount;
        }
      }
    }

  vkCmdPipelineBarrier(cmd, srcStageMask, dstStageMask, VkDependencyFlags(0),
                       memCount, &memBarrier, 0, nullptr, imgCount, imgBarrier);
  }

void VCommandBuffer::aliasBarrier() {
  if(state==NoRecording || impl==nullptr)
    return;
  if(state==RenderPass)
    endRendering();
  resState.flush(*this);
  if(device.vkCmdPipelineBarrier2!=nullptr) {
    VkMemoryBarrier2KHR mb = {};
    mb.sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2_KHR;
    mb.srcStageMask  = computeOnly ? (VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_TRANSFER_BIT_KHR)
                                   : VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT_KHR;
    mb.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT_KHR | VK_ACCESS_2_MEMORY_READ_BIT_KHR;
    mb.dstStageMask  = mb.srcStageMask;
    mb.dstAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT_KHR | VK_ACCESS_2_MEMORY_READ_BIT_KHR;
    VkDependencyInfoKHR dep = {};
    dep.sType              = VK_STRUCTURE_TYPE_DEPENDENCY_INFO_KHR;
    dep.memoryBarrierCount = 1;
    dep.pMemoryBarriers    = &mb;
    device.vkCmdPipelineBarrier2(impl, &dep);
    return;
    }
  VkMemoryBarrier mb = {};
  mb.sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
  mb.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_MEMORY_READ_BIT;
  mb.dstAccessMask = VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_MEMORY_READ_BIT;
  const VkPipelineStageFlags stageMask = computeOnly
      ? (VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT)
      : VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
  vkCmdPipelineBarrier(impl,
                       stageMask,
                       stageMask,
                       VkDependencyFlags(0),
                       1, &mb, 0, nullptr, 0, nullptr);
  }

void VCommandBuffer::forkAsyncCompute(AbstractGraphicsApi::CommandBuffer& asyncCmd) {
  if(state==NoRecording || impl==nullptr || computeOnly)
    return;
  if(state==RenderPass)
    endRendering();
  resState.finalize(*this);
  newChunk();
  AsyncJob job;
  job.forkChunkIdx = uint32_t(chunks.size());
  job.joinChunkIdx = ~0u;
  job.cmd          = &reinterpret_cast<VCommandBuffer&>(asyncCmd);
  asyncJobs.push_back(job);
  state = PostRenderPass;
  }

void VCommandBuffer::joinAsyncCompute() {
  if(state==NoRecording || impl==nullptr || computeOnly)
    return;
  if(state==RenderPass)
    endRendering();
  resState.finalize(*this);
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  // The wait stands apart from the pass that was open here and goes on after it.
  std::string label;
  if(profileQueries!=nullptr && profileQueries->region!=size_t(-1))
    label = profileQueries->regions[profileQueries->region].labelView();
  profileRegion(AsyncWait);
#endif
  newChunk();
  if(!asyncJobs.empty() && asyncJobs.back().joinChunkIdx==~0u)
    asyncJobs.back().joinChunkIdx = uint32_t(chunks.size());
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  profileRegion(label,AfterAsyncWait);
#endif
  state = PostRenderPass;
  }

void VCommandBuffer::vkCmdBeginRenderingKHR(VkCommandBuffer impl, const VkRenderingInfo* info) {
  if(device.props.hasDynRendering) {
    device.vkCmdBeginRenderingKHR(impl,info);
    return;
    }

  auto fbo = device.fboMap.find(info, &passDyn);
  auto fb  = fbo.get();
  passRp   = fbo->pass;

  VkClearValue clr[MaxFramebufferAttachments];
  for(size_t i=0; i<info->colorAttachmentCount; ++i) {
    clr[i].color = info->pColorAttachments[i].clearValue.color;
    }
  if(info->pDepthAttachment!=nullptr) {
    const uint32_t i = info->colorAttachmentCount;
    clr[i].depthStencil = info->pDepthAttachment->clearValue.depthStencil;
    }

  VkRenderPassBeginInfo rinfo = {};
  rinfo.sType       = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
  rinfo.renderPass  = fb->pass->pass;
  rinfo.framebuffer = fb->fbo;
  rinfo.renderArea  = info->renderArea;

  rinfo.clearValueCount   = info->colorAttachmentCount + (info->pDepthAttachment!=nullptr ? 1 : 0);
  rinfo.pClearValues      = clr;

  vkCmdBeginRenderPass(impl, &rinfo, VK_SUBPASS_CONTENTS_INLINE);
  }

void VCommandBuffer::vkCmdEndRenderingKHR(VkCommandBuffer impl) {
  if(device.props.hasDynRendering) {
    device.vkCmdEndRenderingKHR(impl);
    } else {
    vkCmdEndRenderPass(impl);
    }
  }

void VCommandBuffer::pushChunk() {
  if(impl!=nullptr) {
    Chunk ch;
    ch.impl = impl;
    chunks.push(ch);
    impl = nullptr;
    }
  }

VkCommandBuffer VCommandBuffer::allocChunk() {
  if(!freeChunks.empty()) {
    VkCommandBuffer ret = freeChunks.back();
    freeChunks.pop_back();
    return ret;
    }
  VkCommandBuffer ret = nullptr;
  VkCommandBufferAllocateInfo allocInfo = {};
  allocInfo.sType              = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  allocInfo.commandPool        = pool.impl;
  allocInfo.level              = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  allocInfo.commandBufferCount = 1;
  vkAssert(vkAllocateCommandBuffers(device.device.impl,&allocInfo,&ret));
  return ret;
  }

void VCommandBuffer::newChunk() {
  pushChunk();

  impl = allocChunk();

  VkCommandBufferBeginInfo beginInfo = {};
  beginInfo.sType            = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  beginInfo.flags            = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  beginInfo.pInheritanceInfo = nullptr;
  vkAssert(vkBeginCommandBuffer(impl,&beginInfo));

  curVbo                 = VK_NULL_HANDLE;
  curIbo                 = VK_NULL_HANDLE;
  curDrawPipeline        = nullptr;
  curCompPipeline        = nullptr;
  boundDrawPipeline      = VK_NULL_HANDLE;
  boundDrawLayout        = VK_NULL_HANDLE;
  boundDrawSet           = VK_NULL_HANDLE;
  boundDrawSetLayout     = VK_NULL_HANDLE;
  boundCompPipeline      = VK_NULL_HANDLE;
  boundCompLayout        = VK_NULL_HANDLE;
  boundCompSet           = VK_NULL_HANDLE;
  boundCompSetLayout     = VK_NULL_HANDLE;
  pushLayout             = VK_NULL_HANDLE;
  pushData.durty         = true;
  bindings.dirtyGraphics = ~uint32_t(0);
  bindings.dirtyCompute  = ~uint32_t(0);
  bindings.syncedRead    = 0;
  bindings.syncedWrite   = 0;
  pushDescriptors.onNextCmdChunk();
  }

template<class T>
void VCommandBuffer::finalizeImageBarrier(T& bx, const AbstractGraphicsApi::BarrierDesc& b) {
  VkFormat nativeFormat = VK_FORMAT_UNDEFINED;
  if(b.texture!=nullptr) {
    auto& t = *reinterpret_cast<const VTexture*>(b.texture);
    nativeFormat = t.format;
    } else {
    auto& s = *reinterpret_cast<const VSwapchain*>(b.swapchain);
    nativeFormat = s.format();
    }

  bx.subresourceRange.baseMipLevel   = b.mip==uint32_t(-1) ? 0 : b.mip;
  bx.subresourceRange.levelCount     = b.mip==uint32_t(-1) ? VK_REMAINING_MIP_LEVELS : 1;
  bx.subresourceRange.baseArrayLayer = 0;
  bx.subresourceRange.layerCount     = VK_REMAINING_ARRAY_LAYERS;

  if(nativeFormat==VK_FORMAT_D24_UNORM_S8_UINT || nativeFormat==VK_FORMAT_D16_UNORM_S8_UINT || nativeFormat==VK_FORMAT_D32_SFLOAT_S8_UINT)
    bx.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT; else
  if(Detail::nativeIsDepthFormat(nativeFormat))
    bx.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT; else
    bx.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;

  if(b.discard)
    bx.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  }

void VCommandBuffer::addDependency(VSwapchain& s, size_t imgId) {
  VSwapchain::Sync* sc = nullptr;
  for(auto& i:s.sync)
    if(i.imgId==imgId) {
      sc = &i;
      break;
      }

  for(auto i:swapchainSync)
    if(i==sc)
      return;
  assert(sc!=nullptr);
  if(swapchainSync.empty())
    beginSwapchainPart();
  swapchainSync.push_back(sc);
  }

void VCommandBuffer::beginSwapchainPart() {
  // From here on the buffer needs the image of the screen: VDevice::submit lets only this part wait for it, so the
  // work before is not held back, and the wait stands apart from the work in both timers.
  // The stage is the one the semaphore blocks: a timestamp of a later stage could pass it.
  const auto after = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  std::string label;
  const bool  inRegion = profileQueries!=nullptr && profileQueries->region!=size_t(-1);
  if(inRegion) {
    label = profileQueries->regions[profileQueries->region].labelView();
    profileRegion("Swapchain-wait");
    }
#endif
  if(gpuTimerState==GpuTimer::Recording)
    vkCmdWriteTimestamp(impl,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,gpuTimer,2);

  newChunk();
  swapchainFirstChunk = uint32_t(chunks.size());

  if(gpuTimerState==GpuTimer::Recording) {
    vkCmdWriteTimestamp(impl,after,gpuTimer,3);
    gpuTimerWait = true;
    }
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  if(inRegion)
    profileRegion(label,after);
#endif
  }

#endif

