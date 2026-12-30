#pragma once

#include <Tempest/AbstractGraphicsApi>
#include <Tempest/CommandBuffer>
#include <Tempest/RenderPipeline>
#include <Tempest/ComputePipeline>
#include <Tempest/Shader>
#include <Tempest/Attachment>
#include <Tempest/ZBuffer>
#include <Tempest/Texture2d>
#include <Tempest/DescriptorArray>
#include <Tempest/VertexBuffer>
#include <Tempest/IndexBuffer>
#include <Tempest/UniformBuffer>
#include <Tempest/StorageBuffer>
#include <Tempest/StorageImage>
#include <Tempest/AccelerationStructure>
#include <Tempest/Builtin>
#include <Tempest/Swapchain>
#include <Tempest/Except>

#include "videobuffer.h"

#include <filesystem>
#include <vector>

namespace Tempest {

class Fence;
class CommandPool;
class DescriptorSet;
class RenderState;
class RFile;
class Pixmap;
class Color;

class Device {
  public:
    using Props=AbstractGraphicsApi::Props;
    using MemoryBudget=AbstractGraphicsApi::MemoryBudget;
    using GpuTime=AbstractGraphicsApi::GpuTime;
    using ImageMemory=AbstractGraphicsApi::ImageMemory;

    // Scoped thread-local opt-in for VK_SHARING_MODE_CONCURRENT on render-target/storage images
    // that are read or written on the dedicated Vulkan async compute queue. All other images stay
    // VK_SHARING_MODE_EXCLUSIVE so hardware DCC / Z-cull lossless compression stays enabled.
    class AsyncComputeSharingScope final {
      public:
        explicit AsyncComputeSharingScope(bool enable = true) noexcept;
        ~AsyncComputeSharingScope() noexcept;
        AsyncComputeSharingScope(const AsyncComputeSharingScope&) = delete;
        AsyncComputeSharingScope& operator=(const AsyncComputeSharingScope&) = delete;
        static bool current() noexcept;
      private:
        bool prev = false;
      };

    Device(AbstractGraphicsApi& api);
    Device(AbstractGraphicsApi& api, std::string_view name);
    Device(AbstractGraphicsApi& api, DeviceType type);
    Device(const Device&)=delete;
    virtual ~Device();

    void                  waitIdle();

    // On-disk pipeline cache (Vulkan VkPipelineCache, Metal binary archive). Set the directory before
    // the device is created; empty (the default) keeps it off. savePipelineCache() writes it now,
    // the device also writes it when it is destroyed.
    static void           setPipelineCacheDirectory(const std::filesystem::path& dir);
    // On-disk cache of the SPIR-V -> MSL translation (Metal only; other backends ignore it). Same rules as above;
    // verify translates every cached shader again and stops the process on any difference.
    static void           setShaderCacheDirectory(const std::filesystem::path& dir, bool verify = false);
    void                  savePipelineCache();
    // How much device memory this process may hold and holds now: VK_EXT_memory_budget (without it 80 % of the
    // device-local heaps and the allocator's own bytes), Metal's recommendedMaxWorkingSetSize and currentAllocatedSize;
    // `known` is false when nothing is readable. Call it from the thread that owns the device, not every frame.
    MemoryBudget          memoryBudget();
    // The last command buffer measured by Encoder<CommandBuffer>::measureGpuTime. Known once that command buffer is
    // recorded again, so a few frames late. Vulkan only, `serial` stays 0 elsewhere.
    TemporalRange         temporalRange(Size output, TemporalMode mode);
    GpuTime               lastGpuTime();
    // While on, new attachments, depth buffers, storage images and transient heaps share pages of memory that stay with
    // the device when they become empty: targets that change their size again and again do not go to the driver, which
    // takes milliseconds per change on Windows. Such an image starts with what the page held before, not with zeros.
    // Off (the default) gives the empty pages back; images made meanwhile keep theirs. Vulkan only.
    void                  keepImageMemory(bool keep);
    ImageMemory           keptImageMemory();

    [[nodiscard]]
    Fence                 submit(const CommandBuffer& cmd);
    void                  present(Swapchain& sw);

    Swapchain             swapchain(SystemApi::Window* w) const;

    Shader                shader(RFile&          file);
    Shader                shader(const char*     filename);
    Shader                shader(const char16_t* filename);
    Shader                shader(const void* source, const size_t length);

    const Props&          properties() const;

    // Create only new mesh buffers and their BLAS here. Publish them after return.
    void uploadMesh(const std::function<void()>& record) { dev->uploadMesh(record); }

    template<class T>
    VertexBuffer<T>       vbo(const T* arr, size_t arrSize) {
      return vbo(BufferHeap::Device,arr,arrSize);
      }
    template<class T>
    VertexBuffer<T>       vbo(const std::vector<T>& arr){
      return vbo(BufferHeap::Device,arr.data(),arr.size());
      }
    template<class T>
    VertexBuffer<T>       vbo(BufferHeap ht, const T* arr,size_t arrSize);
    template<class T>
    VertexBuffer<T>       vbo(BufferHeap ht, const std::vector<T>& arr) {
      return vbo(ht,arr.data(),arr.size());
      }

    template<class T>
    IndexBuffer<T>        ibo(const T* arr, size_t arrSize) {
      return ibo(BufferHeap::Device,arr,arrSize);
      }
    template<class T>
    IndexBuffer<T>        ibo(const std::vector<T>& arr) {
      return ibo(BufferHeap::Device,arr.data(),arr.size());
      }
    template<class T>
    IndexBuffer<T>        ibo(BufferHeap ht, const T* arr, size_t arrSize);
    template<class T>
    IndexBuffer<T>        ibo(BufferHeap ht, const std::vector<T>& arr) {
      return ibo(ht,arr.data(),arr.size());
      }

    template<class T>
    UniformBuffer<T>      ubo(const T& data)  {
      return implUbo<T>(BufferHeap::Upload,&data);
      }
    template<class T>
    UniformBuffer<T>      ubo(BufferHeap ht, const T& data)  {
      return implUbo<T>(ht,&data);
      }

    StorageBuffer         ssbo(BufferHeap ht, const void* data, size_t size);
    template<class T>
    StorageBuffer         ssbo(BufferHeap ht, const std::vector<T>& arr) {
      return ssbo(ht,arr.data(),arr.size()*sizeof(T));
      }
    StorageBuffer         ssbo(BufferHeap ht, Uninitialized_t data, size_t size);
    StorageBuffer         ssbo(const void* data, size_t size) {
      return ssbo(BufferHeap::Device,data,size);
      }
    StorageBuffer         ssbo(Uninitialized_t data, size_t size) {
      return ssbo(BufferHeap::Device,data,size);
      }
    template<class T>
    StorageBuffer         ssbo(const std::vector<T>& arr) {
      return ssbo(BufferHeap::Device,arr.data(),arr.size()*sizeof(T));
      }

    DescriptorArray       descriptors(const std::vector<const StorageBuffer*>& buf);
    DescriptorArray       descriptors(const StorageBuffer* const *buf, size_t size);
    DescriptorArray       descriptors(const std::vector<const Texture2d*>& tex);
    DescriptorArray       descriptors(const Texture2d* const *tex, size_t size);
    DescriptorArray       descriptors(const std::vector<const Texture2d*>& tex, const Sampler& smp);
    DescriptorArray       descriptors(const Texture2d* const *tex, size_t size, const Sampler& smp);
    // The caller owns the finished frame slot. A fresh array can remember its
    // current bindings without writing them again. A different size requires a new array.
    std::optional<size_t> updateDescriptors(DescriptorArray& dst, const std::vector<const Texture2d*>& tex, bool initialize = false);
    std::optional<size_t> updateDescriptors(DescriptorArray& dst, const std::vector<const StorageBuffer*>& buf, bool initialize = false);
    // The same for some slots only, ascending and without repeats: tex[i] or buf[i] goes to slots[i].
    std::optional<size_t> updateDescriptors(DescriptorArray& dst, const std::vector<uint32_t>& slots, const std::vector<const Texture2d*>& tex);
    std::optional<size_t> updateDescriptors(DescriptorArray& dst, const std::vector<uint32_t>& slots, const std::vector<const StorageBuffer*>& buf);

    Texture2d             texture    (const Pixmap& pm, const bool mips = true);
    // Use the texture after uploadReady() returns true.
    Texture2d             textureAsync(const Pixmap& pm, const bool mips = true);
    Attachment            attachment (TextureFormat frm, const uint32_t w, const uint32_t h, const bool mips = false);
    AbstractGraphicsApi::AttachmentMemReq
                          attachmentMemReq(TextureFormat frm, const uint32_t w, const uint32_t h) const;
    TransientHeap         transientHeap(size_t byteSize, uint32_t memoryTypeBits = ~0u);
    Attachment            attachment (const TransientHeap& heap, size_t offset,
                                      TextureFormat frm, const uint32_t w, const uint32_t h);
    ZBuffer               zbuffer    (TextureFormat frm, const uint32_t w, const uint32_t h);
    StorageImage          image2d    (TextureFormat frm, const uint32_t w, const uint32_t h, const bool mips = false);
    StorageImage          image3d    (TextureFormat frm, const uint32_t w, const uint32_t h, const uint32_t d, const bool mips = false);

    Attachment            attachment (TextureFormat frm, const Size sz, const bool mips = false);
    ZBuffer               zbuffer    (TextureFormat frm, const Size sz);
    StorageImage          image2d    (TextureFormat frm, const Size sz, const bool mips = false);

    AccelerationStructure blas(const std::vector<RtGeometry>& geom);
    AccelerationStructure blas(std::initializer_list<RtGeometry> geom);
    AccelerationStructure blas(const RtGeometry* geom, size_t geomSize);

    template<class V, class I>
    AccelerationStructure blas(const VertexBuffer<V>& vbo, const IndexBuffer<I>& ibo);
    template<class V, class I>
    AccelerationStructure blas(const VertexBuffer<V>& vbo, const IndexBuffer<I>& ibo, size_t offset, size_t count);

    AccelerationStructure tlas(std::initializer_list<RtInstance> geom);
    AccelerationStructure tlas(const std::vector<RtInstance>& geom);
    AccelerationStructure tlas(const RtInstance* geom, size_t geomSize);

    // Top-level structure with its own memory for `capacity` instances (structure and scratch), built inside a frame
    // by Encoder::buildTlas from instances packed by packRtInstances. Every build reuses that memory: a scene that
    // outgrows it needs a new structure, while frames in flight still read the old one.
    AccelerationStructure tlas(Uninitialized_t, size_t capacity);
    // Bytes of one instance in the backend's layout (VkAccelerationStructureInstanceKHR on Vulkan,
    // MTLAccelerationStructureUserIDInstanceDescriptor on Metal).
    size_t                rtInstanceSize() const;
    // An instance of `tlas` kept in a slot between its builds: writes `inst` into `slot`, rtInstanceSize() bytes in the
    // backend's layout. `slot` holds zeros (an inactive instance) or what this call wrote there for `tlas` before.
    // An instance without a BLAS or with an empty one is written inactive: the build keeps it, rays never meet it.
    // On Metal an instance indexes its BLAS in the list of `tlas`, which its builds and the ray queries reading it use:
    // a BLAS keeps one index while any slot holds it, so a change of one slot rewrites no other. On Vulkan an instance
    // addresses its BLAS directly.
    void                  packRtInstance(AccelerationStructure& tlas, const RtInstance& inst, void* slot);

    Pixmap                readPixels(const Texture2d&    t, uint32_t mip=0);
    Pixmap                readPixels(const Attachment&   t, uint32_t mip=0);
    Pixmap                readPixels(const StorageImage& t, uint32_t mip=0);
    void                  readBytes (const StorageBuffer& ssbo, void* out, size_t size);

    RenderPipeline        pipeline(Topology tp,const RenderState& st, const Shader &vs, const Shader &fs);
    RenderPipeline        pipeline(Topology tp,const RenderState& st, const Shader &vs, const Shader &tc, const Shader &te, const Shader &fs);
    RenderPipeline        pipeline(Topology tp,const RenderState& st, const Shader &vs, const Shader &gs, const Shader &fs);
    RenderPipeline        pipeline(const RenderState& st, const Shader &ts, const Shader &ms, const Shader &fs);

    ComputePipeline       pipeline(const Shader &comp);
    CommandBuffer         commandBuffer();
    CommandBuffer         computeCommandBuffer();
    const Builtin&        builtin() const;

  private:
    struct Impl {
      Impl(AbstractGraphicsApi& api, std::string_view name);
      Impl(AbstractGraphicsApi& api, DeviceType type);
      ~Impl();

      AbstractGraphicsApi&            api;
      AbstractGraphicsApi::Device*    dev=nullptr;
      };

    AbstractGraphicsApi&            api;
    Impl                            impl;
    AbstractGraphicsApi::Device*    dev=nullptr;
    Props                           devProps;
    Tempest::Builtin                builtins;

    Texture2d             implTexture(const Pixmap& pm, bool mips, bool async);
    Detail::VideoBuffer   createVideoBuffer(const void* data, size_t size, MemUsage usage, BufferHeap flg);
    RenderPipeline        implPipeline(const RenderState &st, const Shader* shaders[], Topology tp);
    template<class T>
    UniformBuffer<T>      implUbo(BufferHeap ht, const void* data);

    static TextureFormat  formatOf(const Attachment& a);

  friend class RenderPipeline;
  friend class Painter;
  friend class Shader;
  friend class CommandPool;
  friend class CommandBuffer;
  friend class DescriptorSet;

  friend class Texture2d;
  };

template<class T>
inline VertexBuffer<T> Device::vbo(BufferHeap ht, const T* arr, size_t arrSize) {
  if(arrSize==0)
    return VertexBuffer<T>();
  //if(sizeof(T)*arrSize>devProps.vbo.maxRange)
  //  throw std::system_error(Tempest::GraphicsErrc::TooLargeBuffer);

  static const auto   usageBits = MemUsage::VertexBuffer | MemUsage::StorageBuffer | MemUsage::Transfer;
  Detail::VideoBuffer data      = createVideoBuffer(arr,arrSize*sizeof(T),usageBits,ht);
  VertexBuffer<T> vbo(std::move(data),arrSize);
  return vbo;
  }

template<class T>
inline IndexBuffer<T> Device::ibo(BufferHeap ht, const T* arr, size_t arrSize) {
  if(arrSize==0)
    return IndexBuffer<T>();

  static const auto   usageBits = MemUsage::IndexBuffer | MemUsage::StorageBuffer | MemUsage::Transfer;
  Detail::VideoBuffer data      = createVideoBuffer(arr,arrSize*sizeof(T),usageBits,ht);
  IndexBuffer<T>    ibo(std::move(data),arrSize);
  return ibo;
  }

inline StorageBuffer Device::ssbo(BufferHeap ht, const void* data, size_t size) {
  if(size==0)
    return StorageBuffer();
  if(size>devProps.ssbo.maxRange)
    throw std::system_error(Tempest::GraphicsErrc::TooLargeBuffer);

  static const auto usageBits = MemUsage::UniformBuffer | MemUsage::StorageBuffer | MemUsage::Transfer |
                                MemUsage::VertexBuffer  | MemUsage::IndexBuffer   | MemUsage::Indirect |
                                MemUsage::Initialized;
  Detail::VideoBuffer v = createVideoBuffer(data,size,usageBits,ht);
  return StorageBuffer(std::move(v));
  }

inline StorageBuffer Device::ssbo(BufferHeap ht, Uninitialized_t tag, size_t size) {
  if(size==0)
    return StorageBuffer();
  if(size>devProps.ssbo.maxRange)
    throw std::system_error(Tempest::GraphicsErrc::TooLargeBuffer);

  static const auto usageBits = MemUsage::UniformBuffer | MemUsage::StorageBuffer | MemUsage::Transfer |
                                MemUsage::VertexBuffer  | MemUsage::IndexBuffer   | MemUsage::Indirect;
  Detail::VideoBuffer v = createVideoBuffer(nullptr,size,usageBits,ht);
  return StorageBuffer(std::move(v));
  }

template<class T>
inline UniformBuffer<T> Device::implUbo(BufferHeap ht, const void* mem) {
  if(sizeof(T)>devProps.ubo.maxRange)
    throw std::system_error(Tempest::GraphicsErrc::TooLargeBuffer);

  static const auto usageBits = MemUsage::UniformBuffer | MemUsage::StorageBuffer | MemUsage::Transfer;
  Detail::VideoBuffer data = createVideoBuffer(mem,sizeof(T),usageBits,ht);
  UniformBuffer<T> ubo(std::move(data));
  return ubo;
  }

template<class V, class I>
AccelerationStructure Device::blas(const VertexBuffer<V>& vbo, const IndexBuffer<I>& ibo) {
  RtGeometry g{vbo, ibo};
  return blas(&g, 1);
  }

template<class V, class I>
inline AccelerationStructure Device::blas(const VertexBuffer<V>& vbo, const IndexBuffer<I>& ibo, size_t offset, size_t count) {
  RtGeometry g{vbo, ibo, offset, count};
  return blas(&g, 1);
  }

}

