#include "device.h"
#include "utility/smallarray.h"
#include "gapi/pipelinecache.h"

#include <Tempest/Fence>
#include <Tempest/UniformBuffer>
#include <Tempest/File>
#include <Tempest/Pixmap>
#include <Tempest/Except>
#include <Tempest/Log>

#include <algorithm>
#include <string>
#include <cassert>
#include <cstdlib>
#include <cstring>

using namespace Tempest;

namespace {
thread_local bool gAsyncComputeImageSharing = false;
}

Device::AsyncComputeSharingScope::AsyncComputeSharingScope(bool enable) noexcept
  : prev(gAsyncComputeImageSharing) {
  gAsyncComputeImageSharing = enable;
  }

Device::AsyncComputeSharingScope::~AsyncComputeSharingScope() noexcept {
  gAsyncComputeImageSharing = prev;
  }

bool Device::AsyncComputeSharingScope::current() noexcept {
  return gAsyncComputeImageSharing;
  }

#if defined(TEMPEST_BUILD_METAL)
size_t tempestProbeMetalGpuBytes();
void tempestProbeMetalUploadBuffers(size_t&, size_t&);
#endif
#if defined(TEMPEST_BUILD_VULKAN)
size_t tempestProbeVulkanGpuBytes();
#endif

bool tempestLoadProbeEnabled() {
  static const bool enabled = []() {
    const auto* value = std::getenv("JIVAT_LOADPROBE");
    return value!=nullptr && std::strcmp(value,"1")==0;
    }();
  return enabled;
  }

size_t tempestProbeGpuBytes() {
  if(!tempestLoadProbeEnabled())
    return 0;
  size_t bytes = 0;
#if defined(TEMPEST_BUILD_METAL)
  bytes += tempestProbeMetalGpuBytes();
#endif
#if defined(TEMPEST_BUILD_VULKAN)
  bytes += tempestProbeVulkanGpuBytes();
#endif
  return bytes;
  }

void tempestProbeUploadBuffers(size_t& stagingCount, size_t& stagingBytes) {
  stagingCount=stagingBytes=0;
#if defined(TEMPEST_BUILD_METAL)
  tempestProbeMetalUploadBuffers(stagingCount,stagingBytes);
#endif
  }

static uint32_t mipCount(uint32_t w, uint32_t h) {
  uint32_t s = std::max(w,h);
  uint32_t n = 1;
  while(s>1) {
    ++n;
    s = s/2;
    }
  return n;
  }

static uint32_t mipCount(uint32_t w, uint32_t h, uint32_t d) {
  uint32_t s = std::max(std::max(w,h),d);
  uint32_t n = 1;
  while(s>1) {
    ++n;
    s = s/2;
    }
  return n;
  }

Device::Impl::Impl(AbstractGraphicsApi &api, std::string_view name)
  :api(api) {
  dev=api.createDevice(name);
  }

Device::Impl::Impl(AbstractGraphicsApi& api, DeviceType type)
  :api(api) {
  if(type==DeviceType::Unknown) {
    dev=api.createDevice("");
    return;
    }

  auto d = api.devices();
  for(auto& i:d)
    if(i.type==type) {
      dev=api.createDevice(i.name);
      return;
      }
  throw std::system_error(Tempest::GraphicsErrc::NoDevice);
  }

Device::Impl::~Impl() {
  delete dev;
  }

Device::Device(AbstractGraphicsApi& api)
  :Device(api,""){
  }

Device::Device(AbstractGraphicsApi &api, std::string_view name)
  :api(api), impl(api,name), dev(impl.dev), builtins(*this) {
  api.getCaps(dev,devProps);
  }

Device::Device(AbstractGraphicsApi& api, DeviceType type)
  :api(api), impl(api,type), dev(impl.dev), builtins(*this) {
  api.getCaps(dev,devProps);
  }

Device::~Device() {
  }

void Device::setPipelineCacheDirectory(const std::filesystem::path& dir) {
  Detail::PipelineCacheFile::setDirectory(dir);
  }

void Device::setShaderCacheDirectory(const std::filesystem::path& dir, bool verify) {
  Detail::PipelineCacheFile::setShaderDirectory(dir,verify);
  }

void Device::savePipelineCache() {
  impl.dev->savePipelineCache();
  }

void Device::waitIdle() {
  impl.dev->waitIdle();
  }

Device::MemoryBudget Device::memoryBudget() {
  return impl.dev->memoryBudget();
  }

TemporalRange Device::temporalRange(Size output, TemporalMode mode) {
  return impl.dev->temporalRange(output, mode);
  }

Device::GpuTime Device::lastGpuTime() {
  return impl.dev->lastGpuTime();
  }

void Device::keepImageMemory(bool keep) {
  impl.dev->keepImageMemory(keep);
  }

Device::ImageMemory Device::keptImageMemory() {
  return impl.dev->keptImageMemory();
  }

Fence Device::submit(const CommandBuffer &cmd) {
  auto fn = api.submit(dev,cmd.impl.handler);
  return Fence(fn);
  }

void Device::present(Swapchain& sw) {
  api.present(dev,sw.impl.handler);
  }

Shader Device::shader(RFile &file) {
  const size_t fileSize=file.size();

  std::unique_ptr<uint8_t[]> buffer(new uint8_t[fileSize]);
  file.read(reinterpret_cast<char*>(buffer.get()),fileSize);

  size_t size=uint32_t(fileSize);

  Shader f(*this,api.createShader(dev,reinterpret_cast<const char*>(buffer.get()),size));
  return f;
  }

Shader Device::shader(const char *filename) {
  Tempest::RFile file(filename);
  return shader(file);
  }

Shader Device::shader(const char16_t *filename) {
  Tempest::RFile file(filename);
  return shader(file);
  }

Shader Device::shader(const void *source, const size_t length) {
  Shader f(*this,api.createShader(dev,source,length));
  return f;
  }

DescriptorArray Device::descriptors(const std::vector<const StorageBuffer *> &buf) {
  return descriptors(buf.data(), buf.size());
  }

DescriptorArray Device::descriptors(const StorageBuffer * const *buf, size_t size) {
  if(!devProps.descriptors.nonUniformIndexing)
    throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension, "nonUniformIndexing");
  Detail::SmallArray<AbstractGraphicsApi::Buffer*,32> arr(size);
  for(size_t i=0; i<size; ++i)
    arr[i] = buf[i] ? buf[i]->impl.impl.handler : nullptr;
  DescriptorArray d(*this,api.createDescriptors(dev, arr.get(), size));
  return d;
  }

DescriptorArray Device::descriptors(const std::vector<const Texture2d *> &tex) {
  return descriptors(tex.data(), tex.size());
  }

DescriptorArray Device::descriptors(const Texture2d * const *tex, size_t size) {
  if(!devProps.descriptors.nonUniformIndexing)
    throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension, "nonUniformIndexing");
  Detail::SmallArray<AbstractGraphicsApi::Texture*,32> arr(size);
  for(size_t i=0; i<size; ++i)
    arr[i] = tex[i] ? tex[i]->impl.handler : nullptr;
  DescriptorArray d(*this,api.createDescriptors(dev, arr.get(), size, uint32_t(-1)));
  return d;
  }

DescriptorArray Device::descriptors(const std::vector<const Texture2d *> &tex, const Sampler &smp) {
  return descriptors(tex.data(), tex.size(), smp);
  }

DescriptorArray Device::descriptors(const Texture2d * const *tex, size_t size, const Sampler &smp) {
  if(!devProps.descriptors.nonUniformIndexing)
    throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension, "nonUniformIndexing");
  Detail::SmallArray<AbstractGraphicsApi::Texture*,32> arr(size);
  for(size_t i=0; i<size; ++i)
    arr[i] = tex[i] ? tex[i]->impl.handler : nullptr;
  DescriptorArray d(*this,api.createDescriptors(dev, arr.get(), size, uint32_t(-1), smp));
  return d;
  }

std::optional<size_t> Device::updateDescriptors(DescriptorArray& dst, const std::vector<const Texture2d*>& tex, bool initialize) {
  if(!dst.supportsBatchUpdates())
    return std::nullopt;
  Detail::SmallArray<AbstractGraphicsApi::Texture*,32> arr(tex.size());
  for(size_t i=0; i<tex.size(); ++i)
    arr[i] = tex[i]!=nullptr ? tex[i]->impl.handler : nullptr;
  return dst.impl.handler->update(arr.get(),tex.size(),initialize);
  }

std::optional<size_t> Device::updateDescriptors(DescriptorArray& dst, const std::vector<const StorageBuffer*>& buf, bool initialize) {
  if(!dst.supportsBatchUpdates())
    return std::nullopt;
  Detail::SmallArray<AbstractGraphicsApi::Buffer*,32> arr(buf.size());
  for(size_t i=0; i<buf.size(); ++i)
    arr[i] = buf[i]!=nullptr ? buf[i]->impl.impl.handler : nullptr;
  return dst.impl.handler->update(arr.get(),buf.size(),initialize);
  }

std::optional<size_t> Device::updateDescriptors(DescriptorArray& dst, const std::vector<uint32_t>& slots, const std::vector<const Texture2d*>& tex) {
  if(!dst.supportsBatchUpdates() || slots.size()!=tex.size())
    return std::nullopt;
  Detail::SmallArray<AbstractGraphicsApi::Texture*,32> arr(tex.size());
  for(size_t i=0; i<tex.size(); ++i)
    arr[i] = tex[i]!=nullptr ? tex[i]->impl.handler : nullptr;
  return dst.impl.handler->updateSlots(slots.data(),arr.get(),slots.size());
  }

std::optional<size_t> Device::updateDescriptors(DescriptorArray& dst, const std::vector<uint32_t>& slots, const std::vector<const StorageBuffer*>& buf) {
  if(!dst.supportsBatchUpdates() || slots.size()!=buf.size())
    return std::nullopt;
  Detail::SmallArray<AbstractGraphicsApi::Buffer*,32> arr(buf.size());
  for(size_t i=0; i<buf.size(); ++i)
    arr[i] = buf[i]!=nullptr ? buf[i]->impl.impl.handler : nullptr;
  return dst.impl.handler->updateSlots(slots.data(),arr.get(),slots.size());
  }

Swapchain Device::swapchain(SystemApi::Window* w) const {
  return Swapchain(api.createSwapchain(w,impl.dev));
  }

const Device::Props& Device::properties() const {
  return devProps;
  }

Attachment Device::attachment(TextureFormat frm, const uint32_t w, const uint32_t h, const bool mips) {
  if(!devProps.hasSamplerFormat(frm) && !devProps.hasAttachFormat(frm))
    throw std::system_error(Tempest::GraphicsErrc::UnsupportedTextureFormat, formatName(frm));
  if(w>devProps.tex2d.maxSize || h>devProps.tex2d.maxSize)
    throw std::system_error(Tempest::GraphicsErrc::TooLargeTexture, std::to_string(std::max(w,h)));
  uint32_t mipCnt = mips ? mipCount(w,h) : 1;
  Texture2d t(*this,api.createTexture(dev,w,h,mipCnt,frm),w,h,1,frm,false);
  return Attachment(std::move(t));
  }

AbstractGraphicsApi::AttachmentMemReq Device::attachmentMemReq(TextureFormat frm, const uint32_t w, const uint32_t h) const {
  if(!devProps.hasSamplerFormat(frm) && !devProps.hasAttachFormat(frm))
    throw std::system_error(Tempest::GraphicsErrc::UnsupportedTextureFormat, formatName(frm));
  if(w>devProps.tex2d.maxSize || h>devProps.tex2d.maxSize)
    throw std::system_error(Tempest::GraphicsErrc::TooLargeTexture, std::to_string(std::max(w,h)));
  return api.attachmentMemReq(dev, frm, w, h);
  }

TransientHeap Device::transientHeap(size_t byteSize, uint32_t memoryTypeBits) {
  if(byteSize==0)
    return TransientHeap();
  return TransientHeap(api.createTransientHeap(dev, byteSize, memoryTypeBits));
  }

Attachment Device::attachment(const TransientHeap& heap, size_t offset,
                              TextureFormat frm, const uint32_t w, const uint32_t h) {
  if(!devProps.hasSamplerFormat(frm) && !devProps.hasAttachFormat(frm))
    throw std::system_error(Tempest::GraphicsErrc::UnsupportedTextureFormat, formatName(frm));
  if(w>devProps.tex2d.maxSize || h>devProps.tex2d.maxSize)
    throw std::system_error(Tempest::GraphicsErrc::TooLargeTexture, std::to_string(std::max(w,h)));
  if(heap.isEmpty())
    return attachment(frm, w, h, false);
  auto ptex = api.createAliasedTexture(dev, *heap.impl.handler, offset, frm, w, h);
  if(ptex.handler==nullptr)
    return attachment(frm, w, h, false);
  Texture2d t(*this, std::move(ptex), w, h, 1, frm, false);
  return Attachment(std::move(t));
  }

ZBuffer Device::zbuffer(TextureFormat frm, const uint32_t w, const uint32_t h) {
  if(!devProps.hasDepthFormat(frm))
    throw std::system_error(Tempest::GraphicsErrc::UnsupportedTextureFormat, formatName(frm));
  if(w>devProps.tex2d.maxSize || h>devProps.tex2d.maxSize)
    throw std::system_error(Tempest::GraphicsErrc::TooLargeTexture, std::to_string(std::max(w,h)));
  Texture2d t(*this,api.createTexture(dev,w,h,1,frm),w,h,1,frm,false);
  return ZBuffer(std::move(t),!devProps.hasSamplerFormat(frm));
  }

Texture2d Device::texture(const Pixmap& pm, const bool mips) {
  return implTexture(pm,mips,false);
  }

Texture2d Device::textureAsync(const Pixmap& pm, const bool mips) {
  return implTexture(pm,mips,true);
  }

Texture2d Device::implTexture(const Pixmap& pm, bool mips, bool async) {
  TextureFormat format = pm.format();
  uint32_t      mipCnt = mips ? mipCount(pm.w(),pm.h()) : 1;
  const Pixmap* p=&pm;
  Pixmap        alt;

  if(pm.w()>devProps.tex2d.maxSize || pm.h()>devProps.tex2d.maxSize)
    throw std::system_error(Tempest::GraphicsErrc::TooLargeTexture, std::to_string(std::max(pm.w(),pm.h())));

  if(isCompressedFormat(format)){
    if(devProps.hasSamplerFormat(format) && (!mips || pm.mipCount()>1)){
      mipCnt = pm.mipCount();
      } else {
      alt    = Pixmap(pm,TextureFormat::RGBA8);
      p      = &alt;
      format = TextureFormat::RGBA8;
      }
    }

  if(!devProps.hasSamplerFormat(format)) {
    if(format==TextureFormat::RGB8){
      alt    = Pixmap(pm,TextureFormat::RGBA8);
      p      = &alt;
      format = TextureFormat::RGBA8;
      }
    else if(format==TextureFormat::RGB16){
      alt    = Pixmap(pm,TextureFormat::RGBA16);
      p      = &alt;
      format = TextureFormat::RGBA16;
      }
    else if(format==TextureFormat::RGB32F){
      alt    = Pixmap(pm,TextureFormat::RGBA32F);
      p      = &alt;
      format = TextureFormat::RGBA32F;
      }
    else {
      throw std::system_error(Tempest::GraphicsErrc::UnsupportedTextureFormat, formatName(format));
      }
    }

  auto payload=async ? api.createTextureAsync(dev,*p,format,mipCnt) : api.createTexture(dev,*p,format,mipCnt);
  Texture2d t(*this,std::move(payload),p->w(),p->h(),1,format);
  if(tempestLoadProbeEnabled()) {
    size_t bytes = 0;
    for(uint32_t mip=0; mip<t.mipCount(); ++mip) {
      const auto blocks = Pixmap::blockCount(format,std::max(1u,pm.w()>>mip),std::max(1u,pm.h()>>mip));
      bytes += size_t(blocks.w)*size_t(blocks.h)*Pixmap::blockSizeForFormat(format);
      }
    Log::i("[loadprobe-upload] data=",pm.data()," w=",t.w()," h=",t.h()," mips=",t.mipCount(),
           " format=",formatName(format)," bytes=",bytes);
    }
  return t;
  }

StorageImage Device::image2d(TextureFormat frm, const uint32_t w, const uint32_t h, const bool mips) {
  if(!devProps.hasStorageFormat(frm))
    throw std::system_error(Tempest::GraphicsErrc::UnsupportedTextureFormat, formatName(frm));
  if(w>devProps.tex2d.maxSize || h>devProps.tex2d.maxSize)
    throw std::system_error(Tempest::GraphicsErrc::TooLargeTexture, std::to_string(std::max(w,h)));
  uint32_t mipCnt = mips ? mipCount(w,h) : 1;
  Texture2d t(*this,api.createStorage(dev,w,h,mipCnt,frm),w,h,1,frm,false);
  return StorageImage(std::move(t));
  }

StorageImage Device::image3d(TextureFormat frm, const uint32_t w, const uint32_t h, const uint32_t d, const bool mips) {
  if(!devProps.hasStorageFormat(frm))
    throw std::system_error(Tempest::GraphicsErrc::UnsupportedTextureFormat, formatName(frm));
  if(w>devProps.tex3d.maxSize || h>devProps.tex3d.maxSize || d>devProps.tex3d.maxSize)
    throw std::system_error(Tempest::GraphicsErrc::TooLargeTexture, std::to_string(std::max(w,std::max(h,d))));
  uint32_t mipCnt = mips ? mipCount(w,h,d) : 1;
  Texture2d t(*this,api.createStorage(dev,w,h,d,mipCnt,frm),w,h,d,frm,false);
  return StorageImage(std::move(t));
  }

Attachment Device::attachment(TextureFormat frm, const Size sz, const bool mips) {
  if(sz.w<0 || sz.h<0)
    throw std::system_error(Tempest::GraphicsErrc::TooLargeTexture, std::to_string(std::min(sz.w,sz.h)));
  return attachment(frm,sz.w,sz.h,mips);
  }

StorageImage Tempest::Device::image2d(TextureFormat frm, const Size sz, const bool mips) {
  if(sz.w<0 || sz.h<0)
    throw std::system_error(Tempest::GraphicsErrc::TooLargeTexture, std::to_string(std::min(sz.w,sz.h)));
  return image2d(frm,sz.w,sz.h,mips);
  }

ZBuffer Device::zbuffer(TextureFormat frm, const Size sz) {
  if(sz.w<0 || sz.h<0)
    throw std::system_error(Tempest::GraphicsErrc::TooLargeTexture, std::to_string(std::min(sz.w,sz.h)));
  return zbuffer(frm,sz.w,sz.h);
  }

AccelerationStructure Device::blas(const std::vector<RtGeometry>& geom) {
  return blas(geom.data(), geom.size());
  }

AccelerationStructure Device::blas(std::initializer_list<RtGeometry> geom) {
  return blas(geom.begin(), geom.size());
  }

AccelerationStructure Device::blas(const RtGeometry* geom, size_t geomSize) {
  if(!properties().raytracing.rayQuery)
    throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension, "rayQuery");
  if(geomSize==0)
    return AccelerationStructure();

  Detail::SmallArray<AbstractGraphicsApi::RtGeometry,32> g(geomSize);
  for(size_t i=0; i<geomSize; ++i) {
    const uint32_t stride = uint32_t(geom[i].vboStride);
    assert(3*sizeof(float)<=stride); // float3 positions, no overlap

    auto& gx = g[i];
    gx.vbo     = geom[i].vbo->impl.impl.handler;
    gx.vboSz   = geom[i].vbo->byteSize()/stride;
    gx.stride  = geom[i].vboStride;
    gx.ibo     = geom[i].ibo->impl.impl.handler;
    gx.iboSz   = geom[i].iboSize;
    gx.ioffset = geom[i].iboOffset;
    gx.icls    = geom[i].icls;
    }
  auto blas = api.createBottomAccelerationStruct(dev, g.get(), geomSize);
  return AccelerationStructure(*this, std::move(blas));
  }

AccelerationStructure Device::tlas(std::initializer_list<RtInstance> geom) {
  return tlas(geom.begin(),geom.size());
  }

AccelerationStructure Device::tlas(const std::vector<RtInstance>& geom) {
  return tlas(geom.data(),geom.size());
  }

AccelerationStructure Device::tlas(const RtInstance* geom, size_t geomSize) {
  // Instances and their BLAS are dropped together: an empty BLAS must not shift the instances after it onto other BLAS
  std::vector<RtInstance>                                  inst;
  std::vector<AbstractGraphicsApi::AccelerationStructure*> as;
  inst.reserve(geomSize);
  as  .reserve(geomSize);
  for(size_t i=0; i<geomSize; ++i) {
    if(geom[i].blas==nullptr || geom[i].blas->impl.handler==nullptr)
      continue;
    inst.push_back(geom[i]);
    as  .push_back(geom[i].blas->impl.handler);
    }
  auto tlas = api.createTopAccelerationStruct(dev,inst.data(),as.data(),as.size());
  return AccelerationStructure(*this, std::move(tlas));
  }

AccelerationStructure Device::tlas(Uninitialized_t, size_t capacity) {
  if(!properties().raytracing.rayQuery)
    throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension, "rayQuery");
  capacity  = std::max<size_t>(capacity, 1);
  auto tlas = api.createTopAccelerationStruct(dev,capacity);
  return AccelerationStructure(*this, std::move(tlas), capacity);
  }

size_t Device::rtInstanceSize() const {
  return api.rtInstanceSize();
  }

void Device::packRtInstance(AccelerationStructure& tlas, const RtInstance& inst, void* slot) {
  if(tlas.impl.handler==nullptr || tlas.capacity()==0)
    throw std::system_error(Tempest::GraphicsErrc::InvalidAccelerationStructure);
  auto* blas = inst.blas!=nullptr ? inst.blas->impl.handler : nullptr;
  api.packRtInstance(dev, *tlas.impl.handler, inst, blas, slot);
  }

Pixmap Device::readPixels(const Texture2d &t, uint32_t mip) {
  Pixmap pm;
  api.readPixels(dev,pm,t.impl,t.format(),uint32_t(t.w()),uint32_t(t.h()),mip,false);
  return pm;
  }

Pixmap Device::readPixels(const Attachment& t, uint32_t mip) {
  Pixmap pm;
  auto& tx = textureCast<const Texture2d&>(t);
  uint32_t w = t.w();
  uint32_t h = t.h();
  for(uint32_t i=0; i<mip; ++i) {
    w = (w==1 ? 1 : w/2);
    h = (h==1 ? 1 : h/2);
    }
  api.readPixels(dev,pm,tx.impl,tx.format(),w,h,mip,false);
  return pm;
  }

Pixmap Device::readPixels(const StorageImage& t, uint32_t mip) {
  Pixmap pm;
  uint32_t w = t.w();
  uint32_t h = t.h();
  for(uint32_t i=0; i<mip; ++i) {
    w = (w==1 ? 1 : w/2);
    h = (h==1 ? 1 : h/2);
    }
  api.readPixels(dev,pm,t.tImpl.impl,t.format(),w,h,mip,true);
  return pm;
  }

void Device::readBytes(const StorageBuffer& ssbo, void* out, size_t size) {
  api.readBytes(dev,ssbo.impl.impl.handler,out,size);
  }

ComputePipeline Device::pipeline(const Shader& comp) {
  if(!comp.impl)
    return ComputePipeline();
  auto pipe = api.createComputePipeline(dev,comp.impl.handler);
  ComputePipeline f(std::move(pipe));
  return f;
  }

RenderPipeline Device::pipeline(Topology tp, const RenderState &st, const Shader &vs, const Shader &fs) {
  const Shader* sh[] = {&vs,nullptr,nullptr,nullptr,&fs};
  return implPipeline(st,sh,tp);
  }

RenderPipeline Device::pipeline(Topology tp, const RenderState &st, const Shader &vs, const Shader &gs, const Shader &fs) {
  const Shader* sh[] = {&vs,nullptr,nullptr,&gs,&fs};
  return implPipeline(st,sh,tp);
  }

RenderPipeline Device::pipeline(Topology tp, const RenderState &st, const Shader &vs, const Shader &tc, const Shader &te, const Shader &fs) {
  const Shader* sh[] = {&vs,&tc,&te,nullptr,&fs};
  return implPipeline(st,sh,tp);
  }

RenderPipeline Device::implPipeline(const RenderState &st, const Shader* sh[], Topology tp) {
  AbstractGraphicsApi::Shader* shv[5] = {};
  for(size_t i=0; i<5; ++i)
    shv[i] = sh[i]!=nullptr ? sh[i]->impl.handler : nullptr;

  auto pipe = api.createPipeline(dev,st,tp,shv,5);
  RenderPipeline f(std::move(pipe));
  return f;
  }

RenderPipeline Device::pipeline(const RenderState& st, const Shader& ts, const Shader& ms, const Shader& fs) {
  const Shader*                sh [3] = {&ts,&ms,&fs};
  AbstractGraphicsApi::Shader* shv[3] = {};
  for(size_t i=0; i<3; ++i)
    shv[i] = sh[i]!=nullptr ? sh[i]->impl.handler : nullptr;

  auto pipe = api.createPipeline(dev,st,Topology::Triangles,shv,3);
  RenderPipeline f(std::move(pipe));
  return f;
  }

CommandBuffer Device::commandBuffer() {
  CommandBuffer buf(*this,api.createCommandBuffer(dev));
  return buf;
  }

CommandBuffer Device::computeCommandBuffer() {
  CommandBuffer buf(*this,api.createComputeCommandBuffer(dev));
  return buf;
  }

const Builtin& Device::builtin() const {
  return builtins;
  }

Detail::VideoBuffer Device::createVideoBuffer(const void *data, size_t size, MemUsage usage, BufferHeap flg) {
  Detail::VideoBuffer buf(api.createBuffer(dev,data,size,usage,flg), size);
  return  buf;
  }

