#if defined(TEMPEST_BUILD_METAL)

#include "mtdevice.h"
#include "mtshader.h"
#include "thirdparty/spirv_cross/spirv_msl.hpp"

#include <Tempest/Log>
#include <Foundation/NSProcessInfo.h>
#include <objc/runtime.h>
#include <chrono>
#include <cstdlib>
// #include <Metal/MTLPixelFormat.h>

using namespace Tempest;
using namespace Tempest::Detail;

static NsPtr<MTL::Device> mkDevice(std::string_view name) {
  if(name.empty())
    return NsPtr<MTL::Device>(MTL::CreateSystemDefaultDevice());
#if defined(__OSX__)
  auto dev = NsPtr<NS::Array>(MTL::CopyAllDevices());
  for(size_t i=0; i<dev->count(); ++i) {
    NS::Object*  at = dev->object(i);
    MTL::Device* d  = reinterpret_cast<MTL::Device*>(at);
    if(name==d->name()->utf8String()) {
      d->retain();
      return NsPtr<MTL::Device>(d);
      }
    }
#else
  return NsPtr<MTL::Device>(MTL::CreateSystemDefaultDevice());
#endif
  
  return NsPtr<MTL::Device>(nullptr);
  }

static MTL::LanguageVersion languageVersion() {
  auto opt = NsPtr<MTL::CompileOptions>::init();
  // clamp version to hight-most tested in engine
  return std::min<MTL::LanguageVersion>(MTL::LanguageVersion3_1, opt->languageVersion());
  }

static bool metalInt64AtomicsEnvEnabled() {
  const char* v = std::getenv("JIVAT_METAL_INT64_ATOMICS");
  if(v==nullptr || *v=='\0')
    return true;
  return std::strcmp(v, "0")!=0 && std::strcmp(v, "off")!=0 && std::strcmp(v, "false")!=0;
  }

static bool probeMetalInt64MinMaxAtomics(MTL::Device& dev, MTL::LanguageVersion mslVersion) {
  static constexpr const char* kProbeSrc =
      "#include <metal_stdlib>\n"
      "using namespace metal;\n"
      "kernel void k(device ulong* b [[buffer(0)]], uint i [[thread_position_in_grid]]) {\n"
      "  atomic_max_explicit((device atomic_ulong*)&b[i], ulong(i), memory_order_relaxed);\n"
      "}\n";
  auto opt = NsPtr<MTL::CompileOptions>::init();
  opt->setLanguageVersion(mslVersion);
  auto src = NsPtr<NS::String>(NS::String::string(kProbeSrc, NS::UTF8StringEncoding));
  src->retain();
  NS::Error* err = nullptr;
  auto lib = NsPtr<MTL::Library>(dev.newLibrary(src.get(), opt.get(), &err));
  if(lib.get()==nullptr)
    return false;
  auto fnName = NsPtr<NS::String>(NS::String::string("k", NS::UTF8StringEncoding));
  fnName->retain();
  auto fn = NsPtr<MTL::Function>(lib->newFunction(fnName.get()));
  if(fn.get()==nullptr)
    return false;
  err = nullptr;
  auto pso = NsPtr<MTL::ComputePipelineState>(dev.newComputePipelineState(fn.get(), &err));
  return pso.get()!=nullptr;
  }

static std::mutex probeDeviceSync;
static MTL::Device* probeDevice = nullptr;

bool tempestLoadProbeEnabled();

static std::atomic_size_t probeStagingCount = 0;
static std::atomic_size_t probeStagingBytes = 0;
static char probeUploadKey;

// Attach to the Metal object itself: completion of its copy alone does not
// prove that all command-buffer and autorelease owners have released it.
@interface TempestUploadProbe : NSObject {
  size_t bytes;
  }
- (instancetype)initWithBytes:(size_t)bufferBytes;
@end

@implementation TempestUploadProbe
- (instancetype)initWithBytes:(size_t)bufferBytes {
  if((self=[super init])) {
    bytes=bufferBytes;
    ++probeStagingCount;
    probeStagingBytes+=bytes;
    }
  return self;
  }
- (void)dealloc {
  --probeStagingCount;
  probeStagingBytes-=bytes;
  [super dealloc];
  }
@end

void Tempest::Detail::probeMetalUploadBuffer(MTL::Buffer* buffer) {
  if(!tempestLoadProbeEnabled() || buffer==nullptr)
    return;
  auto* tracker=[[TempestUploadProbe alloc] initWithBytes:buffer->allocatedSize()];
  objc_setAssociatedObject(reinterpret_cast<id>(buffer),&probeUploadKey,tracker,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  [tracker release];
  }

void tempestProbeMetalUploadBuffers(size_t& stagingCount, size_t& stagingBytes) {
  stagingCount=probeStagingCount.load();
  stagingBytes=probeStagingBytes.load();
  }

size_t tempestProbeMetalGpuBytes() {
  std::lock_guard<std::mutex> guard(probeDeviceSync);
  return probeDevice ? probeDevice->currentAllocatedSize() : 0;
  }

MtTransientHeap::MtTransientHeap(MtDevice& d, size_t byteSz) : size(byteSz) {
  auto pool = NsPtr<NS::AutoreleasePool>::init();
  auto desc = NsPtr<MTL::HeapDescriptor>::init();
  if(desc==nullptr)
    throw std::system_error(GraphicsErrc::OutOfHostMemory);
  desc->setType(MTL::HeapTypePlacement);
  desc->setStorageMode(MTL::StorageModePrivate);
  desc->setCpuCacheMode(MTL::CPUCacheModeDefaultCache);
  desc->setHazardTrackingMode(MTL::HazardTrackingModeTracked);
  desc->setSize(byteSz);
  impl = NsPtr<MTL::Heap>(d.impl->newHeap(desc.get()));
  if(impl==nullptr)
    throw std::system_error(GraphicsErrc::OutOfVideoMemory);
  size = size_t(impl->size());
  }

MtDevice::MtDevice(std::string_view name, bool validation)
  : impl(mkDevice(name)), samplers(*impl), validation(validation) {
  const auto* syncUploads = std::getenv("JIVAT_METAL_SYNC_UPLOAD");
  syncBufferUploads = syncUploads!=nullptr && std::strcmp(syncUploads,"1")==0;
  const auto* syncTextures = std::getenv("JIVAT_METAL_SYNC_TEXTURE_UPLOAD");
  syncTextureUploads = syncBufferUploads || (syncTextures!=nullptr && std::strcmp(syncTextures,"1")==0);
  if(impl.get()==nullptr)
    throw std::system_error(Tempest::GraphicsErrc::NoDevice);

  if(std::strcmp(impl->name()->utf8String(), "Apple Paravirtual device")==0)
    throw std::system_error(Tempest::GraphicsErrc::NoDevice, "Apple Paravirtual device is not supported");

  queue = NsPtr<MTL::CommandQueue>(impl->newCommandQueue());
  uploadQueue = NsPtr<MTL::CommandQueue>(impl->newCommandQueue());
  aliasEvent  = NsPtr<MTL::Event>(impl->newEvent());
  if(queue.get()==nullptr || uploadQueue.get()==nullptr)
    throw std::system_error(Tempest::GraphicsErrc::NoDevice);

  int32_t majorVersion = 0, minorVersion = 0;
  if([[NSProcessInfo processInfo] respondsToSelector:@selector(operatingSystemVersion)]) {
    NSOperatingSystemVersion ver = [[NSProcessInfo processInfo] operatingSystemVersion];
    majorVersion = int32_t(ver.majorVersion);
    minorVersion = int32_t(ver.minorVersion);
    }
  prop.mslVersion = languageVersion();
  // prop.mslVersion = MTL::LanguageVersion2_2; //testing
  prop.ui32align  = impl->minimumLinearTextureAlignmentForPixelFormat(MTL::PixelFormatR32Uint);
  if(majorVersion>=18) {
    // https://developer.apple.com/documentation/metal/mtlinstanceaccelerationstructuredescriptor/instancetransformationmatrixlayout?language=objc
    prop.transposedRtMatrix = true;
    }
  deductProps(prop,*impl);
  {
    std::string identity = impl->name()->utf8String();
    identity += "\n";
    identity += NS::ProcessInfo::processInfo()->operatingSystemVersionString()->utf8String();
    identity += "\nmsl=" + std::to_string(uint32_t(prop.mslVersion));
    psoCache.init(*impl,identity);
  }
  mslCache.init(MtShader::cacheIdentity(*this));
  if(tempestLoadProbeEnabled()) {
    std::lock_guard<std::mutex> guard(probeDeviceSync);
    probeDevice = impl.get();
    }
  }

MtDevice::~MtDevice() {
  waitIdle();
  if(!tempestLoadProbeEnabled())
    return;
  std::lock_guard<std::mutex> guard(probeDeviceSync);
  if(probeDevice==impl.get())
    probeDevice = nullptr;
  }

AbstractGraphicsApi::MemoryBudget MtDevice::memoryBudget() {
  // The working set Metal recommends for this device (with unified memory: a share of the system memory) and what
  // this process has allocated on it.
  AbstractGraphicsApi::MemoryBudget ret;
  ret.budget   = uint64_t(impl->recommendedMaxWorkingSetSize());
  ret.usage    = uint64_t(impl->currentAllocatedSize());
  ret.shared   = impl->hasUnifiedMemory();
  ret.measured = true;
  ret.known    = ret.budget>0;
  return ret;
  }

void MtDevice::savePipelineCache() {
  psoCache.saveAsync();
  mslCache.saveAsync();
  }

void MtDevice::onSubmit() {
  std::lock_guard<std::mutex> guard(devIdleSync);
  devCmdBuf.fetch_add(1u);
  }

void MtDevice::onFinish() {
  std::lock_guard<std::mutex> guard(devIdleSync);
  devCmdBuf.fetch_add(-1);
  devIdleCv.notify_all();
  }

void MtDevice::waitIdle() {
  std::unique_lock<std::mutex> guard(devIdleSync);
  devIdleCv.wait(guard,[this](){
    return 0==devCmdBuf.load();
    });
  }

std::shared_ptr<MtFence> MtDevice::findAvailableFence() {
  for(int pass=0; pass<2; ++pass) {
    for(uint32_t id=0; id<MaxFences; ++id) {
      auto& i = timeline.timepoint[id];
      if(i==nullptr)
        continue;
      if(!i->isFinalStatus())
        continue;
      if(i.use_count()>1 && pass==0)
        continue;
      if(i.use_count()>1) {
        //NOTE: application may still hold references to `i`
        i = std::make_shared<MtFence>(this);
        }
      i->clear();
      return i;
      }
    }
  return nullptr;
  }

void MtDevice::waitAny(std::unique_lock<std::mutex>& guard) {
  while(true) {
    timeline.cond.wait(guard);
    for(auto& i:timeline.timepoint)
      if(i->isFinalStatus())
        return;
    }
  }

std::shared_ptr<MtFence> MtDevice::aquireFence() {
  std::unique_lock<std::mutex> guard(timeline.sync);

  // reuse signalled fences
  auto f = findAvailableFence();
  if(f!=nullptr)
    return f;
  // allocate one and add to the pool
  for(uint32_t id=0; id<MaxFences; ++id) {
    auto& i = timeline.timepoint[id];
    if(i!=nullptr)
      continue;
    i = std::make_shared<MtFence>(this);
    return i;
    }

  //pool is full - wait on one of the fences and reuse it
  waitAny(guard);
  return findAvailableFence();
  }

MTL::CommandBufferStatus MtDevice::waitFence(MtFence& t, uint64_t timeout) {
  //assert(t.status.is_lock_free());
  if(t.isFinalStatus())
    return t.status.load();

  if(timeout==std::numeric_limits<uint64_t>::max()) {
    std::unique_lock<std::mutex> guard(timeline.sync);
    timeline.cond.wait(guard, [&](){
      return t.isFinalStatus();
      });
    return t.status.load();
    }

  std::unique_lock<std::mutex> guard(timeline.sync);
  timeline.cond.wait_for(guard, std::chrono::milliseconds(timeout), [&](){
    return t.isFinalStatus();
    });
  return t.status.load();
  }

void MtDevice::signalFence(MtFence& t, MTL::CommandBufferStatus st, MTL::CommandBufferError err, NS::Error* desc) {
  if(st==MTL::CommandBufferStatusNotEnqueued ||
     st==MTL::CommandBufferStatusEnqueued ||
     st==MTL::CommandBufferStatusCommitted)
    return;

  if(st==MTL::CommandBufferStatusCompleted) {
    t.status.store(st);
    timeline.cond.notify_all();
    return;
    }

  std::lock_guard<std::mutex> guard(timeline.sync);
  t.status = st;
  t.error  = err;
  if(st==MTL::CommandBufferStatusError) {
    try {
      t.errorStr = desc->description()->cString(NS::UTF8StringEncoding);
      t.errorLog.clear();

      if(auto at = desc->userInfo()->object(MTL::CommandBufferEncoderInfoErrorKey)) {
        auto info = reinterpret_cast<NS::Array*>(at);
        for(size_t i=0; i<info->count(); ++i) {
          auto ix  = reinterpret_cast<MTL::CommandBufferEncoderInfo*>(info->object(i));
          auto str = ix->debugDescription()->cString(NS::UTF8StringEncoding);
          if(!t.errorLog.empty())
            t.errorLog += "\n";
          t.errorLog += str;
          }
        }
      }
    catch(...) {
      // fail to coller error string. Oh well...
      }
    }
  timeline.cond.notify_all();
  }

void MtDevice::handleError(NS::Error *err) {
  if(err==nullptr)
    return;
#if !defined(NDEBUG)
  const char* e = err->localizedDescription()->utf8String();
  Log::d("NSError: \"",e,"\"");
#endif
  throw DeviceLostException();
  }

MTLFX::SpatialScaler& MtDevice::spatialScaler(MTL::Texture& src, MTL::Texture& dst) {
  std::lock_guard<std::mutex> guard(scalerSync);
  for(auto& s:scalers) {
    if(s->inputWidth()==src.width() && s->inputHeight()==src.height() &&
       s->outputWidth()==dst.width() && s->outputHeight()==dst.height() &&
       s->colorTextureFormat()==src.pixelFormat() && s->outputTextureFormat()==dst.pixelFormat())
      return *s;
    }

  auto pool = NsPtr<NS::AutoreleasePool>::init();
  auto desc = NsPtr<MTLFX::SpatialScalerDescriptor>::init();
  desc->setInputWidth (src.width());
  desc->setInputHeight(src.height());
  desc->setOutputWidth (dst.width());
  desc->setOutputHeight(dst.height());
  desc->setColorTextureFormat (src.pixelFormat());
  desc->setOutputTextureFormat(dst.pixelFormat());
  // input is tonemapped, display-referred color
  desc->setColorProcessingMode(MTLFX::SpatialScalerColorProcessingModePerceptual);

  auto scaler = NsPtr<MTLFX::SpatialScaler>(desc->newSpatialScaler(impl.get()));
  if(scaler==nullptr)
    throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension);
  if((src.usage() & scaler->colorTextureUsage())!=scaler->colorTextureUsage() ||
     (dst.usage() & scaler->outputTextureUsage())!=scaler->outputTextureUsage())
    throw std::system_error(Tempest::GraphicsErrc::InvalidTexture);

  // Command buffers do not retain references: keep recent scalers alive while frames may still use them.
  // A resolution change waits for the device to go idle, so dropping the oldest is safe.
  if(scalers.size()>=4)
    scalers.erase(scalers.begin());
  scalers.emplace_back(std::move(scaler));
  return *scalers.back();
  }

bool MtDevice::supportsTemporalReactive() const {
#ifdef __OSX__
  if(@available(macOS 15.0, *))
    return true;
#endif
  return false;
  }

MTLFX::TemporalScaler& MtDevice::temporalScaler(MTL::Texture& color, MTL::Texture& depth, MTL::Texture& motion,
                                                MTL::Texture& dst, MTL::Texture* reactive) {
  std::lock_guard<std::mutex> guard(scalerSync);
  const bool useReactive = (reactive!=nullptr) && supportsTemporalReactive();
  const MTL::PixelFormat reactiveFmt = useReactive ? reactive->pixelFormat() : MTL::PixelFormatInvalid;
  // the scaler keeps the history: a new one only for new sizes or formats
  for(auto& e:temporalScalers) {
    auto& s = e.scaler;
    if(s->inputWidth()==color.width() && s->inputHeight()==color.height() &&
       s->outputWidth()==dst.width() && s->outputHeight()==dst.height() &&
       s->colorTextureFormat()==color.pixelFormat() && s->depthTextureFormat()==depth.pixelFormat() &&
       s->motionTextureFormat()==motion.pixelFormat() && s->outputTextureFormat()==dst.pixelFormat() &&
       e.reactiveFormat==reactiveFmt)
      return *s;
    }

  auto pool = NsPtr<NS::AutoreleasePool>::init();
  auto desc = NsPtr<MTLFX::TemporalScalerDescriptor>::init();
  desc->setInputWidth  (color.width());
  desc->setInputHeight (color.height());
  desc->setOutputWidth (dst.width());
  desc->setOutputHeight(dst.height());
  desc->setColorTextureFormat (color.pixelFormat());
  desc->setDepthTextureFormat (depth.pixelFormat());
  desc->setMotionTextureFormat(motion.pixelFormat());
  desc->setOutputTextureFormat(dst.pixelFormat());
  if(useReactive) {
    desc->setReactiveMaskTextureEnabled(true);
    desc->setReactiveMaskTextureFormat(reactiveFmt);
    }
  // input is linear HDR, already multiplied by the exposure: preExposure 1, no exposure texture
  desc->setAutoExposureEnabled(false);
  // the final upscaler from the first frame: without it MetalFX starts with a slower one and compiles the fast one
  // in the background, and a frame time measured then is not the scaler's
  desc->setRequiresSynchronousInitialization(true);

  // On macOS 27 the scaler is a network: its first creation compiles it for the Neural Engine, which takes a while
  const auto started = std::chrono::steady_clock::now();
  auto scaler = NsPtr<MTLFX::TemporalScaler>(desc->newTemporalScaler(impl.get()));
  if(scaler==nullptr)
    throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension);
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-started).count();
  Log::i("metalfx: temporal scaler ", color.width(), "x", color.height(), " -> ", dst.width(), "x", dst.height(),
         useReactive ? " (reactive)" : "", " made in ", int64_t(ms), " ms");
  if((color .usage() & scaler->colorTextureUsage()) !=scaler->colorTextureUsage()  ||
     (depth .usage() & scaler->depthTextureUsage()) !=scaler->depthTextureUsage()  ||
     (motion.usage() & scaler->motionTextureUsage())!=scaler->motionTextureUsage() ||
     (dst   .usage() & scaler->outputTextureUsage())!=scaler->outputTextureUsage() ||
     (useReactive && (reactive->usage() & scaler->reactiveTextureUsage())!=scaler->reactiveTextureUsage()))
    throw std::system_error(Tempest::GraphicsErrc::InvalidTexture);

  // as with the spatial scalers: frames in flight may still use the older ones
  if(temporalScalers.size()>=2)
    temporalScalers.erase(temporalScalers.begin());
  temporalScalers.push_back(TemporalScalerEntry{std::move(scaler), reactiveFmt});
  return *temporalScalers.back().scaler;
  }

void MtDevice::deductProps(AbstractGraphicsApi::Props& prop, MTL::Device& dev) {
  int32_t majorVersion = 0, minorVersion = 0;
  if([[NSProcessInfo processInfo] respondsToSelector:@selector(operatingSystemVersion)]) {
    NSOperatingSystemVersion ver = [[NSProcessInfo processInfo] operatingSystemVersion];
    majorVersion = int32_t(ver.majorVersion);
    minorVersion = int32_t(ver.minorVersion);
    }

  std::strncpy(prop.name,dev.name()->utf8String(),sizeof(prop.name));
  if(dev.hasUnifiedMemory())
    prop.type = DeviceType::Integrated; else
    prop.type = DeviceType::Discrete;

  // https://developer.apple.com/metal/Metal-Feature-Set-Tables.pdf
  static const TextureFormat smp[] = {TextureFormat::R8,   TextureFormat::RG8,   TextureFormat::RGBA8,
                                      TextureFormat::R16,  TextureFormat::RG16,  TextureFormat::RGBA16,
                                      TextureFormat::R32F, TextureFormat::RG32F, TextureFormat::RGBA32F,
                                      TextureFormat::R32U, TextureFormat::RG32U, TextureFormat::RGBA32U,
                                      TextureFormat::R11G11B10UF, TextureFormat::RGBA16F, TextureFormat::RG16F,
                                     };

  static const TextureFormat att[] = {TextureFormat::R8,   TextureFormat::RG8,   TextureFormat::RGBA8,
                                      TextureFormat::R16,  TextureFormat::RG16,  TextureFormat::RGBA16,
                                      TextureFormat::R32F, TextureFormat::RG32F, TextureFormat::RGBA32F,
                                      TextureFormat::R11G11B10UF, TextureFormat::RGBA16F, TextureFormat::RG16F,
                                     };

  static const TextureFormat sso[] = {TextureFormat::R8,   TextureFormat::RG8,   TextureFormat::RGBA8,
                                      TextureFormat::R16,  TextureFormat::RG16,  TextureFormat::RGBA16,
                                      TextureFormat::R32U, TextureFormat::RG32U, TextureFormat::RGBA32U,
                                      TextureFormat::R32F, TextureFormat::RGBA32F,
                                      TextureFormat::R11G11B10UF, TextureFormat::RGBA16F, TextureFormat::RG16F,
                                     };

  static const TextureFormat ds[]  = {TextureFormat::Depth16, TextureFormat::Depth32F};

  uint64_t smpBit = 0, attBit = 0, dsBit = 0, storBit = 0, atomBit = 0;
  for(auto& i:smp)
    smpBit |= uint64_t(1) << uint64_t(i);
  for(auto& i:att)
    attBit |= uint64_t(1) << uint64_t(i);
  for(auto& i:sso)
    storBit  |= uint64_t(1) << uint64_t(i);
  for(auto& i:ds)
    dsBit  |= uint64_t(1) << uint64_t(i);

  // https://developer.apple.com/documentation/metal/mtlreadwritetexturetier/tier2?language=objc
  // You can check an individual GPU’s support for this feature by inspecting its `readWriteTextureSupport`
  switch(dev.readWriteTextureSupport()) {
    case MTL::ReadWriteTextureTier2:
      //32 bit
      storBit |= uint64_t(1) << TextureFormat::RGBA32F;
      storBit |= uint64_t(1) << TextureFormat::RGBA32U;
      // 16 bit
      storBit |= uint64_t(1) << TextureFormat::RGBA16F;
      // 8 bit
      storBit |= uint64_t(1) << TextureFormat::R8;
      [[fallthrough]];
    case MTL::ReadWriteTextureTier1:
      //32 bit
      storBit |= uint64_t(1) << TextureFormat::R32F;
      storBit |= uint64_t(1) << TextureFormat::R32U;
      [[fallthrough]];
    case MTL::ReadWriteTextureTierNone:
      break;
    }

  if(dev.supportsBCTextureCompression()) {
    static const TextureFormat bc[] = {TextureFormat::DXT1, TextureFormat::DXT3, TextureFormat::DXT5};
    for(auto& i:bc)
      smpBit |= uint64_t(1) << uint64_t(i);
    }
  
#ifdef __OSX__
  if(dev.depth24Stencil8PixelFormatSupported()) {
    static const TextureFormat ds[] = {TextureFormat::Depth24S8};
    for(auto& i:ds) {
      dsBit  |= uint64_t(1) << uint64_t(i);
      smpBit |= uint64_t(1) << uint64_t(i);
      }
    }
#endif

  {
  /* NOTE1: https://developer.apple.com/metal/Metal-Shading-Language-Specification.pdf
   * > You must declare textures with depth formats as one of the following texture data types
   * > depth2d
   *
   * NOTE2: https://github.com/KhronosGroup/SPIRV-Cross/issues/529
   * It seems MSL and Metal validation-layer doesn't really care, if depth is sampled as texture2d<>
   *
   * Testing shows, that texture2d works on MacOS
  */
#ifdef __OSX__
  if(majorVersion>=11 || (majorVersion==10 && minorVersion>=11)) {
    dsBit  |= uint64_t(1) << TextureFormat::Depth32F;
    smpBit |= uint64_t(1) << TextureFormat::Depth32F;
    }
#else
  // no iOS, for Depth32F
#endif

#ifdef __OSX__
  if(majorVersion>=11 || (majorVersion==10 && minorVersion>=12)) {
    dsBit  |= uint64_t(1) << TextureFormat::Depth16;
    smpBit |= uint64_t(1) << TextureFormat::Depth16;
    }
#else
  if(majorVersion>=13) {
    dsBit  |= uint64_t(1) << TextureFormat::Depth16;
    smpBit |= uint64_t(1) << TextureFormat::Depth16;
    }
#endif
  }

  // native or emulated; no extra formats yet
  atomBit  |= uint64_t(1) << TextureFormat::R32U;

  prop.setSamplerFormats(smpBit);
  prop.setAttachFormats (attBit);
  prop.setDepthFormats  (dsBit);
  prop.setStorageFormats(storBit);
  prop.setAtomicFormats (atomBit);

  prop.tex2d.maxSize = 8092;
  prop.tex3d.maxSize = 2048;
  if(dev.supportsFamily(MTL::GPUFamilyApple3)) {
    prop.tex2d.maxSize = 16384;
    }

  prop.render.maxColorAttachments = 4;
  if(dev.supportsFamily(MTL::GPUFamilyApple2))
    prop.render.maxColorAttachments = 8;
  prop.render.maxViewportSize.w    = 8192;
  prop.render.maxViewportSize.h    = 8192;
  prop.render.maxClipCullDistances = 8;

  // https://developer.apple.com/documentation/metal/mtlrendercommandencoder/1515829-setvertexbuffer?language=objc
  prop.vbo.maxAttribs = 31;

  prop.ubo .offsetAlign = 256; //assuming device-local memory
  prop.ssbo.offsetAlign = 16;

  // in fact there is no limit, just recomendation to submit less than 4kb of data
  prop.push.maxRange = 256;

  const auto maxGroupSize = dev.maxThreadsPerThreadgroup();
  prop.compute.maxGroupSize.x = maxGroupSize.width;
  prop.compute.maxGroupSize.y = maxGroupSize.height;
  prop.compute.maxGroupSize.z = maxGroupSize.depth;
  prop.compute.maxInvocations = std::max(std::max(
                                           prop.compute.maxGroupSize.x,
                                           prop.compute.maxGroupSize.y),
                                           prop.compute.maxGroupSize.z);
  prop.compute.maxSharedMemory = dev.maxThreadgroupMemoryLength();

  prop.anisotropy    = true;
  prop.maxAnisotropy = 16;

  prop.spatialUpscale        = MTLFX::SpatialScalerDescriptor::supportsDevice(&dev);
  prop.temporalUpscale       = MTLFX::TemporalScalerDescriptor::supportsDevice(&dev);
  prop.temporalUpscaleName   = "metalfx";
  prop.transientHeapAliasing = true;

  if(dev.supportsFeatureSet(MTL::FeatureSet_macOS_GPUFamily1_v2))
    prop.tesselationShader = false;//true;

  const uint32_t mslVersion = languageVersion();
  if(mslVersion>=MTL::LanguageVersion2_2) {
    // 2.1 for buffers
    // 2.2 for images
    prop.storeAndAtomicVs = true;
    prop.storeAndAtomicFs = true;
    }
  if(dev.supportsFamily(MTL::GPUFamilyMetal3) && mslVersion>=MTL::LanguageVersion3_1 &&
     metalInt64AtomicsEnvEnabled()) {
    prop.bufferInt64Atomics = probeMetalInt64MinMaxAtomics(dev, MTL::LanguageVersion(mslVersion));
    }

  if(dev.supportsFamily(MTL::GPUFamilyMetal3) && dev.argumentBuffersSupport()>=MTL::ArgumentBuffersTier2) {
    prop.descriptors.nonUniformIndexing = true;
    prop.descriptors.maxStorage         = 500000;
    prop.descriptors.maxTexture         = 500000;
    prop.descriptors.maxSamplers        = 2048;
    } else {
    // 30 total bindings + reserve 2 for internal use
    prop.descriptors.maxStorage         = 10;
    prop.descriptors.maxTexture         = 10;
    prop.descriptors.maxSamplers        = 8;
    }

#ifdef __OSX__
  if(majorVersion>=12)
    prop.raytracing.rayQuery = dev.supportsRaytracingFromRender() && dev.supportsRaytracing();
#endif

  if(dev.supportsFamily(MTL::GPUFamilyMetal3) &&
     dev.supportsFamily(MTL::GPUFamilyApple7)) {
    // NOTE: need to disallow MTL::GPUFamilyMac2 - low limits make it usless
    prop.meshlets.taskShader   = true;
    prop.meshlets.meshShader   = true;
    prop.meshlets.maxGroups    = prop.compute.maxGroups;
    prop.meshlets.maxGroupSize = prop.compute.maxGroupSize;
    }
  }

bool MtDevice::useNativeImageAtomic() const {
  return prop.mslVersion>=MTL::LanguageVersion3_1;
  }

uint32_t MtDevice::linearImageAlignment() const {
  return prop.ui32align;
  }
#endif
