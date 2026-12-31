#pragma once

#include <Tempest/SystemApi>
#include <Tempest/Color>
#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <initializer_list>
#include <memory>
#include <functional>
#include <atomic>
#include <optional>
#include <vector>
#include <string_view>

#include "../utility/dptr.h"
#include "flags.h"

namespace Tempest {
  class Pixmap;
  class Color;
  class RenderState;
  class Device;

  namespace Decl {
  enum ComponentType:uint8_t {
    float0, // just trick
    float1,
    float2,
    float3,
    float4,

    int1,
    int2,
    int3,
    int4,

    uint1,
    uint2,
    uint3,
    uint4,

    count
    };

  inline size_t size(Decl::ComponentType t) {
    switch(t) {
      case Decl::float0:
      case Decl::count:
        return 0;
      case Decl::float1:
      case Decl::int1:
      case Decl::uint1:
        return 4;
      case Decl::float2:
      case Decl::int2:
      case Decl::uint2:
        return 8;
      case Decl::float3:
      case Decl::int3:
      case Decl::uint3:
        return 12;
      case Decl::float4:
      case Decl::int4:
      case Decl::uint4:
        return 16;
      }
    return 0;
    }
  }

  enum class ApiFlags : uint16_t{
    NoFlags   =0,
    Validation=1
    };

  inline ApiFlags operator | (ApiFlags a, ApiFlags b){
    return ApiFlags(uint16_t(a)|uint16_t(b));
    }

  inline ApiFlags operator & (ApiFlags a, ApiFlags b){
    return ApiFlags(uint16_t(a)&uint16_t(b));
    }

  enum class DeviceType : uint8_t {
    Unknown   = 0,
    Virtual   = 1,
    Cpu       = 2,
    Integrated= 3,
    Discrete  = 4,
    };


  enum  : uint8_t {
    MaxFramebufferAttachments = 8+1,
    MaxBindings = 32,
    MaxBarriers = 64,
    MaxCmdChunks = 64,
    };

  enum Topology : uint8_t {
    Points   =0,
    Lines    =1,
    Triangles=2,
    };

  enum TextureFormat : uint8_t {
    Undefined,
    R8,
    RG8,
    RGB8,
    RGBA8,
    R16,
    RG16,
    RGB16,
    RGBA16,
    R32F,
    RG32F,
    RGB32F,
    RGBA32F,
    R32U,
    RG32U,
    RGB32U,
    RGBA32U,
    Depth16,
    Depth24x8,
    Depth24S8,
    Depth32F,
    DXT1,
    DXT3,
    DXT5,
    R11G11B10UF,
    RGBA16F,
    RG16F,
    Last
    };

  inline const char* formatName(TextureFormat f) {
    switch(f) {
      case Undefined:   return "Undefined";
      case R8:          return "R8";
      case RG8:         return "RG8";
      case RGB8:        return "RGB8";
      case RGBA8:       return "RGBA8";
      case R16:         return "R16";
      case RG16:        return "RG16";
      case RGB16:       return "RGB16";
      case RGBA16:      return "RGBA16";
      case R32F:        return "R32F";
      case RG32F:       return "RG32F";
      case RGB32F:      return "RGB32F";
      case RGBA32F:     return "RGBA32F";
      case R32U:        return "R32U";
      case RG32U:       return "RG32U";
      case RGB32U:      return "RGB32U";
      case RGBA32U:     return "RGBA32U";
      case Depth16:     return "Depth16";
      case Depth24x8:   return "Depth24x8";
      case Depth24S8:   return "Depth24S8";
      case Depth32F:    return "Depth32F";
      case DXT1:        return "DXT1";
      case DXT3:        return "DXT3";
      case DXT5:        return "DXT5";
      case R11G11B10UF: return "R11G11B10UF";
      case RGBA16F:     return "RGBA16F";
      case RG16F:       return "RG16F";
      case Last:
        break;
      }
    return "Unknown";
    }

  inline bool isDepthFormat(TextureFormat f){
    return f==TextureFormat::Depth16 || f==TextureFormat::Depth24x8 || f==TextureFormat::Depth24S8 || f==TextureFormat::Depth32F;
    }

  inline bool isCompressedFormat(TextureFormat f){
    return f==TextureFormat::DXT1 || f==TextureFormat::DXT3 || f==TextureFormat::DXT5;
    }

  enum class ComponentSwizzle {
    Identity = 0,
    R,
    G,
    B,
    A
    };

  struct ComponentMapping final {
    ComponentSwizzle r = ComponentSwizzle::Identity;
    ComponentSwizzle g = ComponentSwizzle::Identity;
    ComponentSwizzle b = ComponentSwizzle::Identity;
    ComponentSwizzle a = ComponentSwizzle::Identity;

    bool operator==(const ComponentMapping& other) const {
      return r==other.r && g==other.g && b==other.b && a==other.a;
      }
    bool operator!=(const ComponentMapping& other) const {
      return !(*this==other);
      }
    };

  //! Способы фильтрации текстуры.
  enum class Filter : uint8_t {
    //! ближайшая фильтрация
    Nearest,
    //! линейная фильтрация
    Linear,
    //! Count
    Count
    };

  enum class ClampMode : uint8_t {
    ClampToBorder,
    ClampToEdge,
    MirroredRepeat,
    Repeat,
    Count
    };

  struct Sampler final {
    Filter           minFilter = Filter::Linear;
    Filter           magFilter = Filter::Linear;
    Filter           mipFilter = Filter::Linear;

    ClampMode        uClamp    = ClampMode::Repeat;
    ClampMode        vClamp    = ClampMode::Repeat;
    ClampMode        wClamp    = ClampMode::Repeat;

    bool             anisotropic = true;

    static const Sampler& anisotrophy();
    static const Sampler& bilinear();
    static const Sampler& trillinear();
    static const Sampler& nearest();

    static Sampler bilinear(ClampMode c) {
      auto s = bilinear();
      s.setClamping(c);
      return s;
      }

    static Sampler trillinear(ClampMode c) {
      auto s = trillinear();
      s.setClamping(c);
      return s;
      }

    static Sampler nearest(ClampMode c) {
      auto s = nearest();
      s.setClamping(c);
      return s;
      }

    void setClamping(ClampMode c){
      uClamp = c;
      vClamp = c;
      wClamp = c;
      }

    void setFiltration(Filter f){
      minFilter = f;
      magFilter = f;
      mipFilter = f;
      }

    bool operator==(const Sampler& s) const {
      return minFilter==s.minFilter &&
             magFilter==s.magFilter &&
             mipFilter==s.mipFilter &&
             uClamp   ==s.uClamp    &&
             vClamp   ==s.vClamp    &&
             wClamp   ==s.wClamp    &&
             anisotropic==s.anisotropic;
      }

    bool operator!=(const Sampler& s) const {
      return !(*this==s);
      }
    };

  namespace Detail {
    enum class IndexClass:uint8_t {
      i16=0,
      i32
      };
    template<class T>
    inline IndexClass indexCls() { return IndexClass::i16; }

    template<>
    inline IndexClass indexCls<uint16_t>() { return IndexClass::i16; }

    template<>
    inline IndexClass indexCls<uint32_t>() { return IndexClass::i32; }

    inline uint32_t sizeofIndex(Detail::IndexClass icls) {
      switch(icls) {
        case Detail::IndexClass::i16:
          return 2;
        case Detail::IndexClass::i32:
          return 4;
        }
      return 2;
      }

    enum class SyncHint : uint32_t {
      None,
      NoPendingReads,
      };

    class  ResourceState;
    struct FrameBufferDesc;
    }

  class Attachment;
  class ZBuffer;
  class StorageImage;
  class RtInstance;

  struct DispatchIndirectCommand {
    uint32_t x = 0;
    uint32_t y = 0;
    uint32_t z = 0;
    };

  struct DrawIndirectCommand {
    uint32_t vertexCount   = 0;
    uint32_t instanceCount = 0;
    uint32_t firstVertex   = 0;
    uint32_t firstInstance = 0;
    };

  struct DrawIndexedIndirectCommand {
    uint32_t indexCount    = 0;
    uint32_t instanceCount = 0;
    uint32_t firstIndex    = 0;
    int32_t  vertexOffset  = 0;
    uint32_t firstInstance = 0;
    };

  enum class TemporalMode : uint8_t { Auto, Quality, Balanced, Performance, UltraPerformance, Native };
  struct TemporalRange {
    Size optimal{}, minimum{}, maximum{};
    };

  // One frame of a temporal upscale (Encoder::upscaleTemporal: MetalFX Temporal on Metal, DLSS on Vulkan);
  // jitter and motion scales are in input pixels, camera planes in world units (cm in Jivat).
  struct TemporalUpscaleDesc {
    TemporalMode mode = TemporalMode::Auto;
    float    jitterX       = 0;     // the camera's jitter this frame: pixel centre minus the sample point, -0.5..0.5
    float    jitterY       = 0;
    float    motionScaleX  = 1;     // motion texture units to input pixels
    float    motionScaleY  = 1;
    uint32_t inputW        = 0;     // the rendered part of the input; 0 is the whole texture
    uint32_t inputH        = 0;
    uint32_t maxInputW     = 0;     // the largest input this history will be given, for a scale that changes between
    uint32_t maxInputH     = 0;     // frames (Props::temporalUpscaleDynamic); 0 is this frame's
    uint32_t outputW       = 0;     // set by Encoder::upscaleTemporal: the size of `dst`
    uint32_t outputH       = 0;
    bool     reset         = false; // the history is not of this view: a cut, a jump, the first frame
    bool     depthReversed = false; // far is 0
    float    nearPlane     = 0;     // camera near clip plane (>0 when provided)
    float    farPlane      = 0;     // camera far clip plane (>0 when provided)
    float    fovY          = 0;     // vertical field of view in radians (>0 when provided)
    float    deltaTimeSec  = 0;     // elapsed frame time in seconds (0 when unavailable)
    float    preExposure   = 1;     // linear exposure multiplier already applied to input color
    float    sharpness     = 0;     // optional post-upscale RCAS sharpness hint, 0..1
    uint32_t frameIndex    = 0;     // monotonic jitter / temporal frame counter
    };

  enum class AccessOp : uint8_t {
    Discard,
    Preserve,
    Clear,
    Readonly,
    };

  template<AccessOp l>
  struct AccessOpT{};

  static constexpr auto Discard  = AccessOpT<AccessOp::Discard>();
  static constexpr auto Preserve = AccessOpT<AccessOp::Preserve>();
  static constexpr auto Readonly = AccessOpT<AccessOp::Readonly>();

  class AttachmentDesc final {
    public:
      AttachmentDesc() = default;

      AttachmentDesc(Attachment& a, AccessOpT<AccessOp::Discard>  l, AccessOpT<AccessOp::Discard>  s):attachment(&a),load(AccessOp::Discard),store(AccessOp::Discard) {(void)l; (void)s;}
      AttachmentDesc(Attachment& a, AccessOpT<AccessOp::Discard>  l, AccessOpT<AccessOp::Preserve> s):attachment(&a),load(AccessOp::Discard),store(AccessOp::Preserve){(void)l; (void)s;}

      AttachmentDesc(Attachment& a, AccessOpT<AccessOp::Preserve> l, AccessOpT<AccessOp::Discard>  s):attachment(&a),load(AccessOp::Preserve),store(AccessOp::Discard) {(void)l; (void)s;}
      AttachmentDesc(Attachment& a, AccessOpT<AccessOp::Preserve> l, AccessOpT<AccessOp::Preserve> s):attachment(&a),load(AccessOp::Preserve),store(AccessOp::Preserve){(void)l; (void)s;}

      AttachmentDesc(Attachment& a, Tempest::Vec4                 l, AccessOpT<AccessOp::Discard>  s):clear(l),attachment(&a),load(AccessOp::Clear),store(AccessOp::Discard) {(void)l; (void)s;}
      AttachmentDesc(Attachment& a, Tempest::Vec4                 l, AccessOpT<AccessOp::Preserve> s):clear(l),attachment(&a),load(AccessOp::Clear),store(AccessOp::Preserve){(void)l; (void)s;}

      AttachmentDesc(Attachment& a, Tempest::Color                l, AccessOpT<AccessOp::Discard>  s):clear(l.r(),l.g(),l.b(),l.a()),attachment(&a),load(AccessOp::Clear),store(AccessOp::Discard)  {(void)l; (void)s;}
      AttachmentDesc(Attachment& a, Tempest::Color                l, AccessOpT<AccessOp::Preserve> s):clear(l.r(),l.g(),l.b(),l.a()),attachment(&a),load(AccessOp::Clear),store(AccessOp::Preserve) {(void)l; (void)s;}

      AttachmentDesc(ZBuffer&    a, AccessOpT<AccessOp::Discard>  l, AccessOpT<AccessOp::Discard>  s):zbuffer(&a),load(AccessOp::Discard),store(AccessOp::Discard)  {(void)l; (void)s;}
      AttachmentDesc(ZBuffer&    a, AccessOpT<AccessOp::Discard>  l, AccessOpT<AccessOp::Preserve> s):zbuffer(&a),load(AccessOp::Discard),store(AccessOp::Preserve) {(void)l; (void)s;}

      AttachmentDesc(ZBuffer&    a, AccessOpT<AccessOp::Preserve> l, AccessOpT<AccessOp::Discard>  s):zbuffer(&a),load(AccessOp::Preserve),store(AccessOp::Discard)  {(void)l; (void)s;}
      AttachmentDesc(ZBuffer&    a, AccessOpT<AccessOp::Preserve> l, AccessOpT<AccessOp::Preserve> s):zbuffer(&a),load(AccessOp::Preserve),store(AccessOp::Preserve) {(void)l; (void)s;}

      AttachmentDesc(ZBuffer&    a, float                         l, AccessOpT<AccessOp::Discard>  s):clear(l,l,l,l),zbuffer(&a),load(AccessOp::Clear),store(AccessOp::Discard) {(void)l; (void)s;}
      AttachmentDesc(ZBuffer&    a, float                         l, AccessOpT<AccessOp::Preserve> s):clear(l,l,l,l),zbuffer(&a),load(AccessOp::Clear),store(AccessOp::Preserve){(void)l; (void)s;}

      AttachmentDesc(ZBuffer&    a, AccessOpT<AccessOp::Readonly> r):zbuffer(&a),load(AccessOp::Readonly),store(AccessOp::Readonly) {(void)r;}

      Tempest::Vec4 clear      = {};
      Attachment*   attachment = nullptr;
      ZBuffer*      zbuffer    = nullptr;
      AccessOp      load       = AccessOp::Discard;
      AccessOp      store      = AccessOp::Discard;
    };

  struct Uninitialized_t{};
  static constexpr auto Uninitialized = Uninitialized_t();

  class AbstractGraphicsApi {
    protected:
      AbstractGraphicsApi() =default;

    public:
      virtual ~AbstractGraphicsApi()=default;

      class Props {
        public:
          char       name[256] = {};
          DeviceType type = DeviceType::Unknown;

          struct {
            bool firstVertex   = false;
            bool firstInstance = false;
            } indirect;

          struct {
            size_t maxAttribs  = 16;
            size_t maxStride   = 2047;
            } vbo;

          struct {
            size_t maxValue    = 0xFFFFFF;
            } ibo;

          struct {
            size_t offsetAlign = 256;
            size_t maxRange    = 0x10000000;
            } ssbo;

          struct {
            size_t offsetAlign = 1;
            size_t maxRange    = 16384;
            } ubo;
          
          struct {
            size_t maxRange    = 128;
            } push;

          struct {
            size_t maxColorAttachments  = 1;
            size_t maxClipCullDistances = 0; // 0 = no support; at least 4 otherwise
            Size   maxViewportSize      = {4096, 4096};
            } render;

          struct {
            BasicPoint<int,3> maxGroups       = {65535,65535,65535};
            BasicPoint<int,3> maxGroupSize    = {128,128,64};
            int               maxInvocations  = 128;
            size_t            maxSharedMemory = 16*1024;
            } compute;

          struct {
            uint32_t maxSize = 4096;
            } tex2d;

          struct {
            uint32_t maxSize = 2048;
            } tex3d;

          struct {
            bool     nonUniformIndexing = false;
            uint32_t maxStorage         = 500000;
            uint32_t maxTexture         = 500000;
            uint32_t maxSamplers        = 2048;
            } descriptors;

          struct {
            bool rayQuery = false;
            } raytracing;

          struct {
            bool              taskShader         = false;
            bool              meshShader         = false;

            BasicPoint<int,3> maxGroups          = {65535,65535,65535};
            BasicPoint<int,3> maxGroupSize       = {128,128,64};
            } meshlets;

          bool     anisotropy        = false;
          float    maxAnisotropy     = 1.0f;

          bool     tesselationShader = false;
          bool     geometryShader    = false;

          bool     storeAndAtomicVs  = false;
          bool     storeAndAtomicFs  = false;
          bool     bufferInt64Atomics = false;

          bool     memoryModel       = false;
          bool     spatialUpscale    = false;
          bool     temporalUpscale   = false;
          bool     temporalUpscaleDynamic = false; // keeps the history when the input changes its size
          const char* temporalUpscaleName = "";    // "metalfx", "dlss"
          bool     transientHeapAliasing = false;
          bool     asyncCompute          = false;

          bool     hasSamplerFormat(TextureFormat f) const;
          bool     hasAttachFormat (TextureFormat f) const;
          bool     hasDepthFormat  (TextureFormat f) const;
          bool     hasStorageFormat(TextureFormat f) const;
          bool     hasAtomicFormat (TextureFormat f) const;

          void     setSamplerFormats(uint64_t t) { smpFormat  = t; }
          void     setAttachFormats (uint64_t t) { attFormat  = t; }
          void     setDepthFormats  (uint64_t t) { dattFormat = t; }
          void     setStorageFormats(uint64_t t) { storFormat = t; }
          void     setAtomicFormats (uint64_t t) { atomFormat = t; }

        private:
          uint64_t smpFormat =0;
          uint64_t attFormat =0;
          uint64_t dattFormat=0;
          uint64_t storFormat=0;
          uint64_t atomFormat=0;
        };

      // Device memory of this process (Device::memoryBudget); every number in bytes.
      struct MemoryBudget {
        uint64_t budget   = 0;     // how much this process may hold on the device before allocations fail or slow down
        uint64_t usage    = 0;     // how much this process holds on the device now
        uint64_t unused   = 0;     // of `usage`, what it holds but does not use: free space in its allocator's pages
        bool     shared   = false; // the memory is shared with the CPU (an integrated GPU, Apple silicon)
        bool     measured = false; // read from the driver; false: estimated from the heap size and own allocations
        bool     known    = false; // false: nothing readable, the numbers are zero
        };

      // GPU time of the last finished command buffer that asked for it (Encoder<CommandBuffer>::measureGpuTime),
      // without its wait for the image of the screen.
      struct GpuTime {
        uint64_t ns     = 0;
        uint32_t serial = 0; // grows with every result; 0: none yet, or the backend has no such timer
        };

      // Pages of Device::keepImageMemory: what they take from the driver and how much of it images use.
      struct ImageMemory {
        size_t pages = 0;
        size_t held  = 0;
        size_t used  = 0;
        };

      struct NoCopy {
        NoCopy()=default;
        virtual ~NoCopy() = default;
        NoCopy(const NoCopy&) = delete;
        NoCopy(NoCopy&&) = delete;
        NoCopy& operator = (const NoCopy&) = delete;
        NoCopy& operator = (NoCopy&&) = delete;
        };

      struct Shared:NoCopy {
        mutable std::atomic_uint_fast32_t counter{0};
        };

      struct Device:NoCopy {
        virtual ~Device()=default;
        virtual void uploadMesh(const std::function<void()>& record) { record(); }
        virtual void        waitIdle() = 0;
        // Writes the on-disk pipeline cache now (no-op when the backend has none or it is off).
        virtual void        savePipelineCache() {}
        // Cheap enough for once a second on the thread that owns the device; the default: nothing readable.
        virtual MemoryBudget memoryBudget() { return {}; }
        virtual TemporalRange temporalRange(Size, TemporalMode) { return {}; }
        virtual GpuTime      lastGpuTime() { return {}; }
        virtual void         keepImageMemory(bool /*keep*/) {}
        virtual ImageMemory  keptImageMemory() { return {}; }
        };
      struct Fence:NoCopy {
        virtual ~Fence()=default;
        virtual void wait() = 0;
        virtual bool wait(uint64_t time) = 0;

        virtual void setPayload(std::vector<Detail::DSharedPtr<const AbstractGraphicsApi::Shared*>>&&) {}
        };
      struct Swapchain:NoCopy {
        virtual ~Swapchain()=default;
        virtual void          reset()=0;
        virtual uint32_t      currentBackBufferIndex()=0;
        virtual NonUniqResId  syncId() const;
        virtual uint32_t      imageCount() const=0;
        virtual uint32_t      w() const=0;
        virtual uint32_t      h() const=0;
        };
      struct AttachmentMemReq {
        size_t   size           = 0;
        size_t   alignment      = 1;
        uint32_t memoryTypeBits = 0;
        };

      struct TransientHeap:Shared {
        virtual size_t   byteSize() const = 0;
        virtual uint32_t memoryTypeBit() const { return 1u; }
        };

      struct Texture:Shared  {
        virtual uint32_t      mipCount() const = 0;
        virtual bool          uploadReady() { return true; }
        virtual NonUniqResId  syncId() const = 0;
        };
      struct Pipeline:Shared {
        virtual bool   prewarm(std::initializer_list<TextureFormat>, TextureFormat) { return false; }
        virtual IVec3  workGroupSize() const = 0;
        virtual size_t sizeofBuffer(size_t id, size_t arraylen) const = 0;
        };
      struct CompPipeline:Shared {
        virtual IVec3  workGroupSize() const = 0;
        virtual size_t sizeofBuffer(size_t id, size_t arraylen) const = 0;
        };
      struct Shader:Shared   {};
      struct PipelineLay:Shared {}; //TODO: remove
      struct Buffer:Shared   {
        virtual ~Buffer()=default;
        virtual void  update  (const void* data, size_t off, size_t size)=0;
        virtual void  updateAsync(const void* data, size_t off, size_t size) { update(data,off,size); }
        virtual void  read    (      void* data, size_t off, size_t size)=0;
        virtual void* mappedData() { return nullptr; }
        virtual void  flushMapped(size_t /*off*/, size_t /*size*/) {}
        };

      struct RtGeometry {
        const Buffer* vbo    = nullptr;
        const Buffer* ibo    = nullptr;

        size_t             vboSz   = 0;
        size_t             stride  = 0;
        size_t             iboSz   = 0;
        size_t             ioffset = 0;
        Detail::IndexClass icls    = Detail::IndexClass::i32;
        };
      struct BlasBuildCtx {};
      struct AccelerationStructure:Shared {};
      struct DescArray:NoCopy {
        virtual void setTexture(size_t index, Texture* texture);
        virtual bool supportsBatchUpdates() const { return false; }
        virtual std::optional<size_t> update(Texture* const*, size_t, bool) { return std::nullopt; }
        virtual std::optional<size_t> update(Buffer* const*, size_t, bool) { return std::nullopt; }
        virtual std::optional<size_t> updateSlots(const uint32_t*, Texture* const*, size_t) { return std::nullopt; }
        virtual std::optional<size_t> updateSlots(const uint32_t*, Buffer* const*, size_t) { return std::nullopt; }
        };
      struct BarrierDesc {
        const Texture*   texture   = nullptr;
        const Swapchain* swapchain = nullptr;
        uint32_t         swId      = 0;
        uint32_t         mip       = 0;

        ResourceLayout   prev      = ResourceLayout::None;
        ResourceLayout   next      = ResourceLayout::None;
        bool             discard   = false;
        };
      struct SyncDesc {
        SyncStage prev = SyncStage::None;
        SyncStage next = SyncStage::None;
        };

      struct CommandBuffer:NoCopy {
        virtual ~CommandBuffer()=default;

        virtual void beginRendering(const Detail::FrameBufferDesc& fbo, size_t fboSize, uint32_t w, uint32_t h) = 0;
        virtual void endRendering() = 0;

        virtual void barrier(const SyncDesc& sync, const BarrierDesc* desc, size_t cnt) = 0;
        virtual void aliasBarrier();
        virtual void forkAsyncCompute(CommandBuffer& asyncCmd);
        virtual void joinAsyncCompute();
        virtual void measureGpuTime() {}

        virtual void generateMipmap(Texture& image, uint32_t texWidth, uint32_t texHeight, uint32_t mipLevels) = 0;
        virtual void copy(Buffer& dest, size_t offset, Texture& src, uint32_t width, uint32_t height, uint32_t mip) = 0;
        virtual void upscale(Texture& src, Texture& dst);
        virtual void upscaleTemporal(Texture& color, Texture& depth, Texture& motion, Texture& dst,
                                     const TemporalUpscaleDesc& desc, Texture* reactive = nullptr);

        virtual bool isRecording() const = 0;
        virtual void begin(Detail::SyncHint hint);
        virtual void begin()=0;
        virtual void end()  =0;
        virtual void reset()=0;

        virtual void setPipeline(Pipeline& p)=0;
        virtual void setComputePipeline(CompPipeline& p)=0;
        virtual void setGraphicsDescriptorArrayReuse(bool enabled);

        virtual void setPushData(const void* data, size_t size);
        virtual void setBinding (size_t id, Texture *tex, uint32_t mipLevel, const ComponentMapping& m, const Sampler& smp) = 0;
        virtual void setBinding (size_t id, Buffer* buf, size_t offset) = 0;
        virtual void setBinding (size_t id, DescArray* arr) = 0;
        virtual void setBinding (size_t id, AccelerationStructure* tlas) = 0;
        virtual void setBinding (size_t id, const Sampler& smp) = 0;

        virtual void setViewport(const Rect& r)=0;
        virtual void setScissor (const Rect& r)=0;
        virtual void setDebugMarker(std::string_view tag);

        virtual void draw        (const Buffer* vbo, size_t stride, size_t offset, size_t vertexCount,
                                  size_t firstInstance, size_t instanceCount) = 0;
        virtual void drawIndexed (const Buffer* vbo, size_t stride, size_t voffset,
                                  const Buffer& ibo, Detail::IndexClass cls, size_t ioffset, size_t isize,
                                  size_t firstInstance, size_t instanceCount) = 0;

        virtual void drawIndirect(const Buffer& indirect, size_t offset) = 0;
        virtual void drawIndexedIndirect(const Buffer& ibo, Detail::IndexClass cls, const Buffer& indirect, size_t offset) = 0;

        virtual void dispatchMesh(size_t x, size_t y, size_t z);
        virtual void dispatchMeshIndirect(const Buffer& indirect, size_t offset);

        virtual void dispatch(size_t x, size_t y, size_t z) = 0;
        virtual void dispatchIndirect(const Buffer& indirect, size_t offset) = 0;

        // Build of a top-level structure made by createTopAccelerationStruct(d, capacity) in this command buffer;
        // instances may be null when count is 0.
        virtual void buildTlas(AccelerationStructure& tlas, const Buffer* instances, size_t count);
        };

      using PBuffer       = Detail::DSharedPtr<Buffer*>;
      using PTexture      = Detail::DSharedPtr<Texture*>;
      using PRtAs         = Detail::DSharedPtr<AccelerationStructure*>;

      using PPipeline     = Detail::DSharedPtr<Pipeline*>;
      using PCompPipeline  = Detail::DSharedPtr<CompPipeline*>;
      using PShader        = Detail::DSharedPtr<Shader*>;
      using PTransientHeap = Detail::DSharedPtr<TransientHeap*>;

      virtual std::vector<Props> devices() const = 0;

    protected:
      virtual Device*    createDevice(std::string_view gpuName) = 0;

      virtual Swapchain* createSwapchain(SystemApi::Window* w,AbstractGraphicsApi::Device *d) = 0;

      virtual PPipeline  createPipeline(Device* d, const RenderState &st, Topology tp, const Shader* const* sh, size_t cnt)=0;

      virtual PCompPipeline createComputePipeline(Device* d, Shader* shader)=0;

      virtual PShader    createShader(Device *d,const void* source,size_t src_size)=0;
      virtual CommandBuffer*
                         createCommandBuffer(Device* d)=0;
      virtual CommandBuffer*
                         createComputeCommandBuffer(Device* d);

      virtual DescArray* createDescriptors(Device* d, AbstractGraphicsApi::Texture** tex, size_t cnt, uint32_t mipLevel) = 0;
      virtual DescArray* createDescriptors(Device* d, AbstractGraphicsApi::Texture** tex, size_t cnt, uint32_t mipLevel, const Sampler& smp) = 0;
      virtual DescArray* createDescriptors(Device* d, AbstractGraphicsApi::Buffer**  buf, size_t cnt) = 0;

      virtual PBuffer    createBuffer (Device* d, const void* mem, size_t size, MemUsage usage, BufferHeap flg) = 0;
      virtual PTexture   createTexture(Device* d, const Pixmap& p, TextureFormat frm, uint32_t mips) = 0;
      virtual PTexture   createTextureAsync(Device* d, const Pixmap& p, TextureFormat frm, uint32_t mips);
      virtual PTexture   createTexture(Device* d, const uint32_t w, const uint32_t h, uint32_t mips, TextureFormat frm) = 0;
      virtual PTexture   createStorage(Device* d, const uint32_t w, const uint32_t h, uint32_t mips, TextureFormat frm) = 0;
      virtual PTexture   createStorage(Device* d, const uint32_t w, const uint32_t h, const uint32_t depth, uint32_t mips, TextureFormat frm) = 0;

      virtual AttachmentMemReq attachmentMemReq(Device* d, TextureFormat frm, uint32_t w, uint32_t h) const;
      virtual PTransientHeap   createTransientHeap(Device* d, size_t byteSize, uint32_t memoryTypeBits);
      virtual PTexture         createAliasedTexture(Device* d, TransientHeap& heap, size_t offset,
                                                    TextureFormat frm, uint32_t w, uint32_t h);

      virtual PRtAs      createBottomAccelerationStruct(Device* d, const RtGeometry* geom, size_t geomSize);
      virtual PRtAs      createTopAccelerationStruct(Device* d, const RtInstance* geom, AccelerationStructure*const* as, size_t geomSize);
      // Top-level structure with its own memory for `capacity` instances, built by CommandBuffer::buildTlas.
      virtual PRtAs      createTopAccelerationStruct(Device* d, size_t capacity);
      // Size of one instance in the backend's layout, and packing of one instance of `tlas` into its slot
      // (Device::packRtInstance): `as` is the BLAS of `inst`, null for an inactive instance.
      virtual size_t     rtInstanceSize() const;
      virtual void       packRtInstance(Device* d, AccelerationStructure& tlas, const RtInstance& inst,
                                        AccelerationStructure* as, void* slot);

      virtual void       readPixels   (Device* d, Pixmap& out, const PTexture t,
                                       TextureFormat frm, const uint32_t w, const uint32_t h, uint32_t mip, bool storageImg) = 0;
      virtual void       readBytes    (Device* d, Buffer* buf, void* out, size_t size) = 0;

      virtual void       present(Device *d, Swapchain* sw) = 0;
      virtual auto       submit (Device *d, CommandBuffer* cmd) -> std::shared_ptr<AbstractGraphicsApi::Fence> = 0;

      virtual void       getCaps(Device *d, Props& caps)=0;

    friend class Tempest::Device;
    };

namespace Detail {
  struct Bindings {
    AbstractGraphicsApi::NoCopy* data  [MaxBindings] = {};
    Sampler                      smp   [MaxBindings] = {};
    ComponentMapping             map   [MaxBindings] = {};
    uint32_t                     offset[MaxBindings] = {}; // ssbo offset or texture mip-level
    uint32_t                     array               = {};

    bool operator == (const Bindings& other) const;
    bool operator != (const Bindings& other) const;

    bool contains(const AbstractGraphicsApi::NoCopy* res) const;
    };

  struct FrameBufferDesc {
    TextureFormat                   frm  [MaxFramebufferAttachments+1] = {};
    AttachmentDesc                  desc [MaxFramebufferAttachments+1] = {};
    AbstractGraphicsApi::Texture*   att  [MaxFramebufferAttachments+1] = {};
    AbstractGraphicsApi::Swapchain* sw   [MaxFramebufferAttachments+1] = {};
    uint32_t                        imgId[MaxFramebufferAttachments+1] = {};
    };

  };
}
