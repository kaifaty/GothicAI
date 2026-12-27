#pragma once

#include <Tempest/AbstractGraphicsApi>
#include "vulkan_sdk.h"

#include "gapi/vulkan/vcommandpool.h"
#include "gapi/vulkan/vframebuffermap.h"
#include "gapi/vulkan/vpushdescriptor.h"
#include "gapi/vulkan/vswapchain.h"
#include "gapi/resourcestate.h"
#include "gapi/shaderreflection.h"

#include "../utility/smallarray.h"
#include <vector>
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
#include <string>
#include <string_view>
#endif

namespace Tempest {
namespace Detail {

class VDevice;
class VCommandPool;

class VPipeline;
class VCompPipeline;
class VBuffer;
class VTexture;

#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
struct VFrameProfileQueries {
  static constexpr uint32_t MaxQueries=256;
  // [0] start and [1] end of the command buffer, then a begin/end pair per debug-marker region.
  static constexpr uint32_t MaxTimestamps=512;
  struct Region {
    char        labelBuf[48] = {};
    uint8_t     labelLen     = 0;
    std::string overflowLabel;
    uint32_t    first=0;
    uint64_t    drawCalls=0, dispatchCalls=0;
    bool        timed=false;

    std::string_view labelView() const {
      if(labelLen==uint8_t(-1))
        return overflowLabel;
      return std::string_view(labelBuf, labelLen);
      }
    };
  VkDevice device=VK_NULL_HANDLE;
  VkQueryPool pool=VK_NULL_HANDLE;       // pipeline statistics; null without the device feature
  VkQueryPool timestamps=VK_NULL_HANDLE; // null when the buffer's queue has no timestampValidBits
  uint32_t count=0, timestampCount=0;
  uint64_t timestampMask=0;
  double   timestampPeriod=0;
  bool active=false, valid=true, passes=false;
  std::vector<Region> regions;
  size_t region=size_t(-1);
  void* record=nullptr;     // geometry (triangles)
  void* gpuRecord=nullptr;  // gpu_ns of the attempt
  void* passRecord=nullptr; // .gpu.csv rows
  // Buffers this frame sent to the async compute queue. The frame's last graphics batch waits for them, so its fence
  // covers their results too.
  std::vector<std::shared_ptr<VFrameProfileQueries>> async;
  ~VFrameProfileQueries();
  void addAsync(const std::shared_ptr<VFrameProfileQueries>& query);
  void complete(bool success);
  // `graphics` holds the start and the end of the frame on the graphics queue; null when they are unknown.
  void completeTimes(bool success, const VFrameProfileQueries* frame, const uint64_t* graphics);
  bool readTicks(uint64_t* ticks) const;
  bool span(const uint64_t* ticks, uint32_t first, uint64_t& ns) const;
  };
#endif

class VCommandBuffer:public AbstractGraphicsApi::CommandBuffer {
  public:
    enum RpState : uint8_t {
      NoRecording,
      Idle,
      RenderPass,
      PostRenderPass,
      Compute,
      };

    VCommandBuffer()=delete;
    VCommandBuffer(VDevice &device,
                   VkCommandPoolCreateFlags flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
                   bool computeOnly=false);
    ~VCommandBuffer();

    void reset() override;

    void begin(SyncHint hint) override;
    void begin() override;
    void end() override;
    bool isRecording() const override;

    void beginRendering(const Detail::FrameBufferDesc& fbo, size_t fboSize, uint32_t w, uint32_t h) override;
    void endRendering() override;

    void setViewport(const Rect& r) override;
    void setScissor (const Rect& r) override;
    void setDebugMarker(std::string_view tag) override;

    void setPipeline(AbstractGraphicsApi::Pipeline& p) override;
    void setComputePipeline(AbstractGraphicsApi::CompPipeline& p) override;
    void setGraphicsDescriptorArrayReuse(bool enabled) override;

    void setPushData(const void* data, size_t size) override;
    void setBinding (size_t id, AbstractGraphicsApi::Texture*   tex, uint32_t mipLevel, const ComponentMapping& m, const Sampler& smp) override;
    void setBinding (size_t id, AbstractGraphicsApi::Buffer*    buf, size_t offset) override;
    void setBinding (size_t id, AbstractGraphicsApi::DescArray* arr) override;
    void setBinding (size_t id, AbstractGraphicsApi::AccelerationStructure* tlas) override;
    void setBinding (size_t id, const Sampler& smp) override;

    void draw       (const AbstractGraphicsApi::Buffer* vbo, size_t stride, size_t voffset, size_t vsize, size_t firstInstance, size_t instanceCount) override;
    void drawIndexed(const AbstractGraphicsApi::Buffer* vbo, size_t stride, size_t voffset,
                     const AbstractGraphicsApi::Buffer& ibo, Detail::IndexClass cls,
                     size_t ioffset, size_t isize, size_t firstInstance, size_t instanceCount) override;

    void drawIndirect(const AbstractGraphicsApi::Buffer& indirect, size_t offset) override;
    void drawIndexedIndirect(const AbstractGraphicsApi::Buffer& ibo, Detail::IndexClass cls,
                             const AbstractGraphicsApi::Buffer& indirect, size_t offset) override;

    void dispatchMesh(size_t x, size_t y, size_t z) override;
    void dispatchMeshIndirect(const AbstractGraphicsApi::Buffer& indirect, size_t offset) override;

    void dispatch    (size_t x, size_t y, size_t z) override;
    void dispatchIndirect(const AbstractGraphicsApi::Buffer& indirect, size_t offset) override;

    void bless(AbstractGraphicsApi::Texture& tex, ResourceLayout layout);
    void barrier(const AbstractGraphicsApi::SyncDesc& s, const AbstractGraphicsApi::BarrierDesc* desc, size_t cnt) override;
    void aliasBarrier() override;
    void forkAsyncCompute(AbstractGraphicsApi::CommandBuffer& asyncCmd) override;
    void joinAsyncCompute() override;
    void measureGpuTime() override;

    void generateMipmap(AbstractGraphicsApi::Texture& image, uint32_t texWidth, uint32_t texHeight, uint32_t mipLevels) override;
#if defined(TEMPEST_BUILD_DLSS)
    void upscaleTemporal(AbstractGraphicsApi::Texture& color, AbstractGraphicsApi::Texture& depth, AbstractGraphicsApi::Texture& motion,
                         AbstractGraphicsApi::Texture& dst, const TemporalUpscaleDesc& desc, AbstractGraphicsApi::Texture* reactive) override;
#endif

    void copy(AbstractGraphicsApi::Texture& dest, size_t width, size_t height, size_t mip, const AbstractGraphicsApi::Buffer&  src, size_t offset);
    void copy(AbstractGraphicsApi::Buffer&  dest, size_t offset, AbstractGraphicsApi::Texture& src, uint32_t width, uint32_t height, uint32_t mip) override;
    void copy(AbstractGraphicsApi::Buffer&  dest, size_t offsetDest, const AbstractGraphicsApi::Buffer& src, size_t offsetSrc, size_t size);
    void copy(AbstractGraphicsApi::Buffer&  dest, size_t offsetDest, const void* src, size_t size);

    void fill(AbstractGraphicsApi::Texture& dest, uint32_t val);
    void fill(AbstractGraphicsApi::Buffer&  dest, size_t offsetDest, uint32_t val, size_t size);

    void buildBlas(VkAccelerationStructureKHR dest, AbstractGraphicsApi::Buffer& bbo,
                   AbstractGraphicsApi::BlasBuildCtx& ctx, AbstractGraphicsApi::Buffer& scratch);

    void buildTlas(VkAccelerationStructureKHR dest, AbstractGraphicsApi::Buffer& tbo,
                   const AbstractGraphicsApi::Buffer* instances, uint32_t numInstances,
                   AbstractGraphicsApi::Buffer& scratch);
    void buildTlas(AbstractGraphicsApi::AccelerationStructure& tlas, const AbstractGraphicsApi::Buffer* instances, size_t count) override;

    struct Chunk {
      VkCommandBuffer impl = nullptr;
      };
    struct AsyncJob {
      uint32_t        forkChunkIdx = 0;
      uint32_t        joinChunkIdx = ~0u;
      VCommandBuffer* cmd          = nullptr;
      };
    Detail::SmallList<Chunk,32>    chunks;
    std::vector<VSwapchain::Sync*> swapchainSync;
    uint32_t                       swapchainFirstChunk = ~0u;
    std::vector<AsyncJob>          asyncJobs;
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
    std::shared_ptr<VFrameProfileQueries> profileQueries;
#endif

  protected:
    void addDependency(VSwapchain& s, size_t imgId);
    void beginSwapchainPart();
    void vkCmdPipelineBarrier2(VkCommandBuffer impl, const VkDependencyInfoKHR* info);
    void vkCmdBeginRenderingKHR(VkCommandBuffer impl, const VkRenderingInfo* info);
    void vkCmdEndRenderingKHR(VkCommandBuffer impl);

    void blit(AbstractGraphicsApi::Texture& src, uint32_t srcW, uint32_t srcH, uint32_t srcMip,
              AbstractGraphicsApi::Texture& dst, uint32_t dstW, uint32_t dstH, uint32_t dstMip);

    template<class T>
    void finalizeImageBarrier(T& bx, const AbstractGraphicsApi::BarrierDesc& desc);

    void pushChunk();
    void newChunk();
    VkCommandBuffer allocChunk();
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
    void profileBegin();
    void profileDraw();
    void profileDispatch();
    void profileRegion(std::string_view tag, VkPipelineStageFlagBits stage = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    void profileTimestamp(uint32_t id, VkPipelineStageFlagBits stage = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
#endif

    void            bindVbo(const VBuffer& vbo, size_t stride);
    void            implSetUniforms(const PipelineStage st);
    void            implSetPushData(const PipelineStage st);
    void            handleSync(const ShaderReflection::LayoutDesc& lay, const ShaderReflection::SyncDesc& sync, PipelineStage st);
    void            clearBindlessL1(uint64_t newEpoch);
    VkDescriptorSet lookupBindlessL1(VkDescriptorSetLayout dLay, uint32_t active, uint64_t hash) const;
    void            storeBindlessL1(VkDescriptorSetLayout dLay, uint32_t active, uint64_t hash, VkDescriptorSet set);

    struct PipelineInfo:VkPipelineRenderingCreateInfoKHR {
      VkFormat colorFrm[MaxFramebufferAttachments];
      };

    struct Push {
      uint8_t            data[256] = {};
      uint8_t            size      = 0;
      bool               durty     = false;
      };

    struct Bindings : Detail::Bindings {
      NonUniqResId read          = NonUniqResId::I_None;
      NonUniqResId write         = NonUniqResId::I_None;
      bool         host          = false;
      uint32_t     dirtyGraphics = ~uint32_t(0);
      uint32_t     dirtyCompute  = ~uint32_t(0);
      uint32_t     syncedRead    = 0;
      uint32_t     syncedWrite   = 0;
      };

    VDevice&                                device;
    VCommandPool                            pool;
    VkCommandBuffer                         impl=nullptr;
    std::vector<VkCommandBuffer>            freeChunks;

    ResourceState                           resState;
    std::shared_ptr<VFramebufferMap::RenderPass> passRp;
    PipelineInfo                            passDyn = {};

    Push                                    pushData;
    Bindings                                bindings;
    VPushDescriptor                         pushDescriptors;

    RpState                                 state             = NoRecording;
    VPipeline*                              curDrawPipeline   = nullptr;
    VCompPipeline*                          curCompPipeline   = nullptr;
    VkPipeline                              boundDrawPipeline  = VK_NULL_HANDLE;
    VkPipelineLayout                        boundDrawLayout    = VK_NULL_HANDLE;
    VkDescriptorSet                         boundDrawSet       = VK_NULL_HANDLE;
    VkDescriptorSetLayout                   boundDrawSetLayout = VK_NULL_HANDLE;
    VkPipeline                              boundCompPipeline  = VK_NULL_HANDLE;
    VkPipelineLayout                        boundCompLayout    = VK_NULL_HANDLE;
    VkDescriptorSet                         boundCompSet       = VK_NULL_HANDLE;
    VkDescriptorSetLayout                   boundCompSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout                        pushLayout        = VK_NULL_HANDLE;
    VkBuffer                                curVbo            = VK_NULL_HANDLE;
    VkBuffer                                curIbo            = VK_NULL_HANDLE;
    Detail::IndexClass                      curIboCls         = Detail::IndexClass::i16;
    size_t                                  vboStride         = 0;
    bool                                    reuseDescriptorArrays = false;
    bool                                    splitDescriptors      = false;

    static constexpr size_t BindlessL1Sets = 16;
    static constexpr size_t BindlessL1Ways = 2;
    struct BindlessL1Entry {
      uint64_t                     hash      = 0;
      VkDescriptorSetLayout        dLay      = VK_NULL_HANDLE;
      VkDescriptorSet              set       = VK_NULL_HANDLE;
      uint32_t                     active    = 0;
      uint32_t                     arrayMask = 0;
      AbstractGraphicsApi::NoCopy* data  [MaxBindings] = {};
      uint32_t                     offset[MaxBindings] = {};
      Sampler                      smp   [MaxBindings] = {};
      ComponentMapping             map   [MaxBindings] = {};
      };
    BindlessL1Entry                         bindlessL1[BindlessL1Sets][BindlessL1Ways] = {};
    uint8_t                                 bindlessL1Next[BindlessL1Sets]             = {};
    uint64_t                                bindlessL1Epoch                            = 0;

    bool                                    isDbgRegion = false;
    bool                                    computeOnly = false;

    // measureGpuTime: timestamps read when the buffer is recorded again: [0] start, [1] end, and around the wait for
    // the screen, if the buffer draws into it, [2] all work before and [3] the first work after
    enum class GpuTimer : uint8_t { None, Recording, Pending };
    void                                    collectGpuTime();
    VkQueryPool                             gpuTimer      = VK_NULL_HANDLE;
    GpuTimer                                gpuTimerState = GpuTimer::None;
    bool                                    gpuTimerWait  = false; // [2] and [3] are written
  };

}}
