#if defined(TEMPEST_BUILD_METAL)

#include "mtcommandbuffer.h"

#include "mtbuffer.h"
#include "mtdevice.h"
#include "mtpipeline.h"
#include "mtpipelinelay.h"
#include "mtdescriptorarray.h"
#include "mttexture.h"
#include "mtswapchain.h"
#include "mtaccelerationstructure.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
#include "frameprofile.h"

// OPENGOTHIC_GPU_SKIP="SSAO,Fog-LUTs": draws and dispatches under these debug markers are dropped,
// so the GPU time a pass costs shows up in the frame profile (docs/performance.md); the picture breaks.
// Spaces do not count: "ShadowMap#1" names the marker "ShadowMap #1".
static std::string noSpaces(std::string s) {
  s.erase(std::remove(s.begin(),s.end(),' '),s.end());
  return s;
  }
static bool skipPass(const std::string& label) {
  static const std::string skip = [] { auto v = std::getenv("OPENGOTHIC_GPU_SKIP"); return v!=nullptr ? ","+noSpaces(v)+"," : std::string(); }();
  return !skip.empty() && !label.empty() && skip.find(","+noSpaces(label)+",")!=std::string::npos;
  }
#define T_SKIP_PASS() if(skipPass(activeLabel)) return
#define T_PROFILE_DRAW() profileCommand(false)
#define T_PROFILE_DISPATCH() profileCommand(true)
#else
#define T_SKIP_PASS()
#define T_PROFILE_DRAW()
#define T_PROFILE_DISPATCH()
#endif

using namespace Tempest;
using namespace Tempest::Detail;

#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
struct MtCommandBuffer::GpuProfile {
  static constexpr size_t MaxSamples=512;
  struct Pass {
    FrameProfile::GpuPass data;
    size_t first=0, samples=0;
    bool external=false; // encoded by a library (MetalFX): no samples, the gap between the neighbouring rows
    std::string lastLabel;
    };
  NsPtr<MTL::CounterSampleBuffer> buffer;
  std::vector<Pass> passes;
  size_t samples=0;

  explicit GpuProfile(MtDevice& device) {
    // Apple Silicon exposes timestamps at stage boundaries, including the
    // start and end of compute encoders.
    if(!device.impl->supportsCounterSampling(MTL::CounterSamplingPointAtStageBoundary))
      return;
    auto sets=device.impl->counterSets();
    for(size_t i=0;i<sets->count();++i) {
      auto set=static_cast<MTL::CounterSet*>(sets->object(i));
      if(!set->name()->isEqualToString(MTL::CommonCounterSetTimestamp))
        continue;
      auto desc=NsPtr<MTL::CounterSampleBufferDescriptor>::init();
      desc->setCounterSet(set);
      desc->setStorageMode(MTL::StorageModeShared);
      desc->setSampleCount(MaxSamples);
      NS::Error* error=nullptr;
      buffer=NsPtr<MTL::CounterSampleBuffer>(device.impl->newCounterSampleBuffer(desc.get(),&error));
      break;
      }
    }

  size_t begin(const char* type, size_t count) {
    Pass pass;
    pass.data.type=type;
    pass.first=samples;
    if(buffer!=nullptr && samples+count<=MaxSamples) {
      pass.samples=count;
      samples+=count;
      }
    passes.emplace_back(std::move(pass));
    return passes.size()-1;
    }

  void external(const char* type, std::string_view label) {
    const size_t id=begin(type,0);
    passes[id].external=true;
    this->label(id,label);
    }

  void label(size_t index, std::string_view label) {
    if(index==size_t(-1)) return;
    if(label.empty()) label="unlabelled";
    auto& pass=passes[index];
    if(pass.lastLabel==label) return;
    if(!pass.data.labels.empty()) pass.data.labels+=" | ";
    pass.data.labels+=label;
    pass.lastLabel=label;
    }
  };

void MtCommandBuffer::profileCommand(bool dispatch) {
  FrameProfile::add(dispatch ? FrameProfile::Amount::DispatchCalls : FrameProfile::Amount::DrawCalls,1);
  if(!gpuProfile || profilePass==size_t(-1))
    return;
  if(dispatch && gpuProfile->buffer!=nullptr) {
    const auto& previous = gpuProfile->passes[profilePass].lastLabel;
    // Isolate the two visibility dispatch groups from their neighbours for
    // stage-boundary timing. Split only before actual dispatches, so a marker
    // followed by a render pass does not create an empty compute encoder.
    if(!previous.empty() && previous!=activeLabel && (previous=="Visibility" || activeLabel=="Visibility")) {
      setEncoder(E_None,nullptr);
      setComputePipeline(*curCompPipeline);
      }
    }
  auto& pass=gpuProfile->passes[profilePass];
  if(dispatch)
    ++pass.data.dispatchCalls;
  else
    ++pass.data.drawCalls;
  gpuProfile->label(profilePass,activeLabel);
  }

void MtCommandBuffer::submitGpuProfile() {
  if(!gpuProfile)
    return;
  auto* record=FrameProfile::gpuPassesSubmitted();
  if(record==nullptr)
    return;
  auto profile=gpuProfile;
  impl->addCompletedHandler(^(MTL::CommandBuffer* completed) {
    auto pool=NsPtr<NS::AutoreleasePool>::init();
    NS::Data* resolved=nullptr;
    if(completed->status()==MTL::CommandBufferStatusCompleted && profile->buffer!=nullptr && profile->samples>0)
      resolved=profile->buffer->resolveCounterRange(NS::Range(0,profile->samples));
    const auto bytes=reinterpret_cast<const void* (*)(const void*,SEL)>(objc_msgSend);
    const auto* timestamps=resolved!=nullptr ? static_cast<const MTL::CounterResultTimestamp*>(bytes(resolved,sel_registerName("bytes"))) : nullptr;
    const auto count=resolved!=nullptr ? resolved->length()/sizeof(MTL::CounterResultTimestamp) : 0;
    std::vector<FrameProfile::GpuPass> passes;
    passes.reserve(profile->passes.size());
    std::vector<uint64_t> spanBegin(profile->passes.size(),0), spanEnd(profile->passes.size(),0);
    for(const auto& pass:profile->passes) {
      auto data=pass.data;
      if(data.labels.empty()) data.labels="unlabelled";
      bool valid=timestamps!=nullptr && pass.samples>0 && pass.first+pass.samples<=count;
      if(valid) {
        uint64_t first=uint64_t(-1),last=0;
        for(size_t i=0;i<pass.samples;i+=2) {
          const auto begin=timestamps[pass.first+i].timestamp;
          const auto end=timestamps[pass.first+i+1].timestamp;
          if(begin==MTL::CounterErrorValue || end==MTL::CounterErrorValue || begin==0 || end<begin) {
            valid=false;
            break;
            }
          first=std::min(first,begin);
          last=std::max(last,end);
          if(pass.samples==4) {
            if(i==0) data.vertexNs=end-begin;
            else data.fragmentNs=end-begin;
            }
          }
        if(valid) {
          data.gpuNs=last-first;
          // a render pass starts its vertices early, before what it reads is done: its fragments start the use
          spanBegin[passes.size()]=pass.samples==4 ? timestamps[pass.first+2].timestamp : first;
          spanEnd  [passes.size()]=last;
          }
        }
      data.valid=valid;
      if(!valid) data.gpuNs=data.vertexNs=data.fragmentNs=0;
      passes.emplace_back(std::move(data));
      }
    // a library's encoders (MetalFX): from the end of the last timed row before them to the start of the next one
    // (of its fragments, for a render pass)
    for(size_t i=0;i<passes.size();++i) {
      if(!profile->passes[i].external)
        continue;
      size_t prev=i, next=i+1;
      while(prev>0 && !(passes[prev-1].valid && !profile->passes[prev-1].external))
        --prev;
      while(next<passes.size() && !(passes[next].valid && !profile->passes[next].external))
        ++next;
      if(prev==0 || next>=passes.size() || spanBegin[next]<spanEnd[prev-1])
        continue;
      passes[i].gpuNs=spanBegin[next]-spanEnd[prev-1];
      passes[i].valid=true;
      }
    FrameProfile::gpuPassesCompleted(record,std::move(passes));
    });
  }
#endif

static MTL::LoadAction mkLoadOp(const AccessOp m) {
  switch(m) {
    case AccessOp::Clear:    return MTL::LoadActionClear;
    case AccessOp::Preserve: return MTL::LoadActionLoad;
    case AccessOp::Discard:  return MTL::LoadActionDontCare;
    case AccessOp::Readonly: return MTL::LoadActionLoad;
    }
  return MTL::LoadActionDontCare;
  }

static MTL::StoreAction mkStoreOp(const AccessOp m) {
  switch(m) {
    case AccessOp::Clear:    return MTL::StoreActionStore;
    case AccessOp::Preserve: return MTL::StoreActionStore;
    case AccessOp::Discard:  return MTL::StoreActionDontCare;
    case AccessOp::Readonly: return MTL::StoreActionStore;
    }
  return MTL::StoreActionDontCare;
  }

static MTL::ClearColor mkClearColor(const Vec4& c) {
  MTL::ClearColor ret;
  ret.red   = c.x;
  ret.green = c.y;
  ret.blue  = c.z;
  ret.alpha = c.w;
  return ret;
  }

MtCommandBuffer::MtCommandBuffer(MtDevice& dev)
  : device(dev) {
  reset();
  }

MtCommandBuffer::~MtCommandBuffer() {
  }

bool MtCommandBuffer::isRecording() const {
  // FIXME
  return encDraw!=nullptr || encComp!=nullptr || encBlit!=nullptr || encAs!=nullptr;
  }

void MtCommandBuffer::begin() {
  reset();
  }

void MtCommandBuffer::end() {
  setEncoder(E_None,nullptr);
  }

void MtCommandBuffer::reset() {
  auto pool = NsPtr<NS::AutoreleasePool>::init();
  auto desc = NsPtr<MTL::CommandBufferDescriptor>::init();
  desc->setRetainedReferences(false);
  desc->setErrorOptions(MTL::CommandBufferErrorOptionEncoderExecutionStatus);

  impl = NsPtr<MTL::CommandBuffer>(device.queue->commandBuffer(desc.get()));
  impl->retain();
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  profilePass=size_t(-1);
  static const bool passTiming=[] {
    const auto* value=std::getenv("OPENGOTHIC_GPU_PASSES");
    return value!=nullptr && std::strcmp(value,"1")==0;
    }();
  if(FrameProfile::enabled() && passTiming) {
    // A completion callback owns its sample buffer until resolve has finished,
    // independently of the fence callback and the next use of this frame slot.
    if(!gpuProfile || gpuProfile.use_count()!=1)
      gpuProfile=std::make_shared<GpuProfile>(device);
    gpuProfile->passes.clear();
    gpuProfile->samples=0;
    }
  else
    gpuProfile.reset();
#endif
  }

void MtCommandBuffer::beginRendering(const FrameBufferDesc& fbo, size_t fboSize, uint32_t width, uint32_t height) {
  curFbo.depthFormat = MTL::PixelFormatInvalid;
  curFbo.numColors   = 0;

  auto pool = NsPtr<NS::AutoreleasePool>::init();
  auto desc = NsPtr<MTL::RenderPassDescriptor>::init();
  for(size_t i=0; i<fboSize; ++i) {
    auto& dx = fbo.desc[i];
    if(dx.zbuffer!=nullptr) {
      auto& t = *reinterpret_cast<MtTexture*>(fbo.att[i]);
      desc->depthAttachment()->setTexture    (t.impl.get());
      desc->depthAttachment()->setLoadAction (mkLoadOp (dx.load));
      desc->depthAttachment()->setStoreAction(mkStoreOp(dx.store));
      desc->depthAttachment()->setClearDepth (dx.clear.x);
      curFbo.depthFormat = nativeFormat(fbo.frm[i]);
      continue;
      }
    auto clr = desc->colorAttachments()->object(i);
    if(fbo.sw[i]!=nullptr) {
      auto& s = *reinterpret_cast<MtSwapchain*>(fbo.sw[i]);
      clr->setTexture(s.img[fbo.imgId[i]].tex.get());
      curFbo.colorFormat[curFbo.numColors] = s.format();
      } else {
      auto& t = *reinterpret_cast<MtTexture*>(fbo.att[i]);
      clr->setTexture(t.impl.get());
      curFbo.colorFormat[curFbo.numColors] = nativeFormat(fbo.frm[i]);
      }
    clr->setLoadAction (mkLoadOp (dx.load));
    clr->setStoreAction(mkStoreOp(dx.store));
    clr->setClearColor (mkClearColor(dx.clear));
    ++curFbo.numColors;
    }

  setEncoder(E_Draw,desc.get());

  // [enc setFrontFacingWinding:MTLWindingCounterClockwise];
  setViewport(Rect(0,0,width,height));
  }

void MtCommandBuffer::endRendering() {
  setEncoder(E_None,nullptr);
  }

void MtCommandBuffer::barrier(const AbstractGraphicsApi::SyncDesc&, const AbstractGraphicsApi::BarrierDesc*, size_t) {
  // nop
  }

void MtCommandBuffer::aliasBarrier() {
  T_SKIP_PASS();
  setEncoder(E_None, nullptr);
  if(device.aliasEvent==nullptr)
    return;
  const uint64_t val = device.aliasEventValue.fetch_add(1u, std::memory_order_relaxed) + 1u;
  impl->encodeSignalEvent(device.aliasEvent.get(), val);
  impl->encodeWait(device.aliasEvent.get(), val);
  }

void MtCommandBuffer::setEncoder(MtCommandBuffer::EncType e, MTL::RenderPassDescriptor* desc) {
  if(encDraw!=nullptr && e!=E_Draw) {
    if(isDbgRegion) {
      encDraw->popDebugGroup();
      isDbgRegion = false;
      }
    encDraw->endEncoding();
    encDraw = NsPtr<MTL::RenderCommandEncoder>();
    bindings.durty = true;
    pushData.durty = true;
    clearUseResource();
    }
  if(encComp!=nullptr && e!=E_Comp) {
    if(isDbgRegion) {
      encComp->popDebugGroup();
      isDbgRegion = false;
      }
    encComp->endEncoding();
    encComp = NsPtr<MTL::ComputeCommandEncoder>();
    bindings.durty = true;
    pushData.durty = true;
    clearUseResource();
    }
  if(encBlit!=nullptr && e!=E_Blit) {
    if(isDbgRegion) {
      encBlit->popDebugGroup();
      isDbgRegion = false;
      }
    encBlit->endEncoding();
    encBlit = NsPtr<MTL::BlitCommandEncoder>();
    bindings.durty = true;
    pushData.durty = true;
    clearUseResource();
    }
  if(encAs!=nullptr && e!=E_As) {
    if(isDbgRegion) {
      encAs->popDebugGroup();
      isDbgRegion = false;
      }
    encAs->endEncoding();
    encAs = NsPtr<MTL::AccelerationStructureCommandEncoder>();
    bindings.durty = true;
    pushData.durty = true;
    clearUseResource();
    }

  switch(e) {
    case E_None: {
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
      profilePass=size_t(-1);
#endif
      break;
      }
    case E_Draw: {
      if(encDraw!=nullptr) {
        if(isDbgRegion) {
          encDraw->popDebugGroup();
          isDbgRegion = false;
          }
        encDraw->endEncoding();
        encDraw = NsPtr<MTL::RenderCommandEncoder>();
        }
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
      if(gpuProfile) {
        profilePass=gpuProfile->begin("render",4);
        const auto& pass=gpuProfile->passes[profilePass];
        if(pass.samples!=0) {
          auto attachment=desc->sampleBufferAttachments()->object(0);
          attachment->setSampleBuffer(gpuProfile->buffer.get());
          attachment->setStartOfVertexSampleIndex(pass.first);
          attachment->setEndOfVertexSampleIndex(pass.first+1);
          attachment->setStartOfFragmentSampleIndex(pass.first+2);
          attachment->setEndOfFragmentSampleIndex(pass.first+3);
          }
        }
#endif
      encDraw = NsPtr<MTL::RenderCommandEncoder>(impl->renderCommandEncoder(desc));
      encDraw->retain();
      break;
      }
    case E_Comp: {
      if(encComp!=nullptr)
        return;
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
      if(gpuProfile) {
        profilePass=gpuProfile->begin("compute",2);
        const auto& pass=gpuProfile->passes[profilePass];
        auto computeDesc=NsPtr<MTL::ComputePassDescriptor>::init();
        if(pass.samples!=0) {
          auto attachment=computeDesc->sampleBufferAttachments()->object(0);
          attachment->setSampleBuffer(gpuProfile->buffer.get());
          attachment->setStartOfEncoderSampleIndex(pass.first);
          attachment->setEndOfEncoderSampleIndex(pass.first+1);
          }
        encComp=NsPtr<MTL::ComputeCommandEncoder>(impl->computeCommandEncoder(computeDesc.get()));
        }
      else
#endif
        encComp = NsPtr<MTL::ComputeCommandEncoder>(impl->computeCommandEncoder());
      encComp->retain();
      break;
      }
    case E_Blit: {
      if(encBlit!=nullptr)
        return;
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
      if(gpuProfile) {
        profilePass=gpuProfile->begin("blit",2);
        const auto& pass=gpuProfile->passes[profilePass];
        auto blitDesc=NsPtr<MTL::BlitPassDescriptor>::init();
        if(pass.samples!=0) {
          auto attachment=blitDesc->sampleBufferAttachments()->object(0);
          attachment->setSampleBuffer(gpuProfile->buffer.get());
          attachment->setStartOfEncoderSampleIndex(pass.first);
          attachment->setEndOfEncoderSampleIndex(pass.first+1);
          }
        encBlit=NsPtr<MTL::BlitCommandEncoder>(impl->blitCommandEncoder(blitDesc.get()));
        }
      else
#endif
        encBlit = NsPtr<MTL::BlitCommandEncoder>(impl->blitCommandEncoder());
      encBlit->retain();
      break;
      }
    case E_As: {
      if(encAs!=nullptr)
        return;
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
      if(gpuProfile) {
        profilePass=gpuProfile->begin("compute",2);
        const auto& pass=gpuProfile->passes[profilePass];
        auto asDesc=NsPtr<MTL::AccelerationStructurePassDescriptor>::init();
        if(pass.samples!=0) {
          auto attachment=asDesc->sampleBufferAttachments()->object(0);
          attachment->setSampleBuffer(gpuProfile->buffer.get());
          attachment->setStartOfEncoderSampleIndex(pass.first);
          attachment->setEndOfEncoderSampleIndex(pass.first+1);
          }
        encAs=NsPtr<MTL::AccelerationStructureCommandEncoder>(impl->accelerationStructureCommandEncoder(asDesc.get()));
        }
      else
#endif
        encAs = NsPtr<MTL::AccelerationStructureCommandEncoder>(impl->accelerationStructureCommandEncoder());
      encAs->retain();
      break;
      }
    }
  implSetDebugLabel();
  }

void MtCommandBuffer::setComputePipeline(AbstractGraphicsApi::CompPipeline &p) {
  setEncoder(E_Comp,nullptr);

  auto& px = reinterpret_cast<MtCompPipeline&>(p);
  encComp->setComputePipelineState(px.impl.get());
  curCompPipeline = &px;
  curLay          = &px.lay;
  localSize       = px.localSize;
  maxTotalThreadsPerThreadgroup = uint32_t(px.impl->maxTotalThreadsPerThreadgroup());
  bindings.durty = true;
  pushData.durty = true;
  }

void MtCommandBuffer::setPushData(const void* data, size_t size) {
  pushData.size = uint8_t(size);
  std::memcpy(pushData.data, data, size);

  pushData.durty = true;
  }

void MtCommandBuffer::setBinding(size_t id, AbstractGraphicsApi::Texture* tex, uint32_t mipLevel,
                                 const ComponentMapping& map, const Sampler& smp) {
  bindings.data  [id] = tex;
  bindings.smp   [id] = smp;
  bindings.map   [id] = map;
  bindings.offset[id] = mipLevel;
  bindings.durty      = true;
  bindings.array      = bindings.array & ~(1u << id);
  }

void MtCommandBuffer::setBinding(size_t id, AbstractGraphicsApi::Buffer* buf, size_t offset) {
  bindings.data  [id] = buf;
  bindings.offset[id] = uint32_t(offset);
  bindings.durty      = true;
  bindings.array      = bindings.array & ~(1u << id);
  }

void MtCommandBuffer::setBinding(size_t id, AbstractGraphicsApi::DescArray* arr) {
  bindings.data[id] = arr;
  bindings.durty    = true;
  bindings.array    = bindings.array | (1u << id);
  }

void MtCommandBuffer::setBinding(size_t id, AbstractGraphicsApi::AccelerationStructure* tlas) {
  bindings.data[id] = tlas;
  bindings.durty    = true;
  bindings.array    = bindings.array & ~(1u << id);
  }

void MtCommandBuffer::setBinding(size_t id, const Sampler& smp) {
  bindings.smp[id] = smp;
  bindings.durty   = true;
  bindings.array   = bindings.array & ~(1u << id);
  }

void MtCommandBuffer::implSetUniforms(const PipelineStage st) {
  if(!bindings.durty)
    return;
  bindings.durty = false;

  auto& lay = curLay->lay;
  auto& mtl = curLay->bind;

  for(size_t i=0; i<lay.size(); ++i) {
    auto& l = lay[i];
    if(l.stage==0)
      continue;
    auto  data   = bindings.data  [l.layout];
    auto  offset = bindings.offset[l.layout];
    auto& smp    = bindings.smp   [l.layout];
    auto& map    = bindings.map   [l.layout];

    switch(l.cls) {
      case ShaderReflection::Push:
      case ShaderReflection::Count:
        break;
      case ShaderReflection::Ubo:
      case ShaderReflection::SsboR:
      case ShaderReflection::SsboRW: {
        if(l.isArray()) {
          auto& arr = *reinterpret_cast<MtDescriptorArray*>(data);
          useResource(arr, l.stage);
          setBindless(mtl[i], &arr.data(), arr.size());
          }
        else if(T_LIKELY(data!=nullptr)) {
          auto buf  = reinterpret_cast<MtBuffer*>(data);
          setBuffer(mtl[i], buf->impl.get(), offset);
          } else {
          setBuffer(mtl[i], nullptr, 0);
          }
        break;
        }
      case ShaderReflection::Texture:
      case ShaderReflection::Image: {
        if(l.isArray()) {
          auto& arr = *reinterpret_cast<MtDescriptorArray*>(data);
          useResource(arr, l.stage);
          setBindless(mtl[i], &arr.data(), arr.size());
          } else {
          auto* sx  = &device.samplers.get(smp);
          auto& tex = reinterpret_cast<MtTexture*>(data)->view(map, offset);
          setTexture(mtl[i], &tex, sx);
          }
        break;
        }
      case ShaderReflection::ImgR:
      case ShaderReflection::ImgRW: {
        auto* tex  = reinterpret_cast<MtTexture*>(data);
        auto& view = tex->view(ComponentMapping(), offset);
        setImage(mtl[i], &view, tex->linearMem.get()); //FIXME: mip-mapping for linear ssbo
        break;
        }
      case ShaderReflection::Sampler: {
        auto sx  = &device.samplers.get(smp);
        setTexture(mtl[i], nullptr, sx);
        break;
        }
      case ShaderReflection::Tlas: {
        auto& tlas = *reinterpret_cast<MtTopAccelerationStructure*>(data);
        useResource(tlas, l.stage);
        setTlas(mtl[i], tlas.impl.get());
        break;
        }
      }
    }
  implSetAlux(st);
  }

void MtCommandBuffer::implSetAlux(const PipelineStage st) {
  const auto& lay              = *curLay;
  const auto  bufferSizeBuffer = lay.bufferSizeBuffer;

  if(bufferSizeBuffer==ShaderReflection::None)
    return;

  uint32_t bufSz[MtShader::MSL_BUFFER_LENGTH_SIZE] = {};

  if(bufferSizeBuffer & ShaderReflection::Task) {
    fillBufferSizeBuffer(bufSz, ShaderReflection::Task);
    encDraw->setObjectBytes(bufSz, sizeof(bufSz), MtShader::MSL_BUFFER_LENGTH);
    }
  if(bufferSizeBuffer & ShaderReflection::Mesh) {
    fillBufferSizeBuffer(bufSz, ShaderReflection::Mesh);
    encDraw->setMeshBytes(bufSz, sizeof(bufSz), MtShader::MSL_BUFFER_LENGTH);
    }
  if(bufferSizeBuffer & ShaderReflection::Vertex) {
    fillBufferSizeBuffer(bufSz, ShaderReflection::Vertex);
    encDraw->setVertexBytes(bufSz, sizeof(bufSz), MtShader::MSL_BUFFER_LENGTH);
    }
  if(bufferSizeBuffer & ShaderReflection::Fragment) {
    fillBufferSizeBuffer(bufSz, ShaderReflection::Fragment);
    encDraw->setFragmentBytes(bufSz, sizeof(bufSz), MtShader::MSL_BUFFER_LENGTH);
    }
  if(bufferSizeBuffer & ShaderReflection::Compute) {
    fillBufferSizeBuffer(bufSz, ShaderReflection::Compute);
    encComp->setBytes(bufSz, sizeof(bufSz), MtShader::MSL_BUFFER_LENGTH);
    }
  }

void MtCommandBuffer::implSetPushData(const PipelineStage st) {
  if(!pushData.durty)
    return;
  pushData.durty = false;

  auto& mtl = curLay->bindPush;
  auto& l   = curLay->pb;

  if(l.stage==0)
    return;

  const uint32_t sz = l.size; // spirv-size, actual size can be bigger
  assert(sz<=pushData.size);

  if(mtl.bindTs!=uint32_t(-1)) {
    encDraw->setObjectBytes(pushData.data, mtl.mslPushSize, mtl.bindTs);
    }
  if(mtl.bindMs!=uint32_t(-1)) {
    encDraw->setMeshBytes(pushData.data, mtl.mslPushSize, mtl.bindMs);
    }
  if(mtl.bindVs!=uint32_t(-1)) {
    encDraw->setVertexBytes(pushData.data, mtl.mslPushSize, mtl.bindVs);
    }
  if(mtl.bindFs!=uint32_t(-1)) {
    encDraw->setFragmentBytes(pushData.data, mtl.mslPushSize, mtl.bindFs);
    }
  if(mtl.bindCs!=uint32_t(-1)) {
    encComp->setBytes(pushData.data, mtl.mslPushSize, mtl.bindCs);
    }
  }

void MtCommandBuffer::fillBufferSizeBuffer(uint32_t* ret, ShaderReflection::Stage stage) {
  const auto& lay = *curLay;
  auto& lx  = lay.lay;
  auto& mtl = lay.bind;
  for(size_t i=0; i<lx.size(); ++i) {
    if(lx[i].cls!=ShaderReflection::SsboR && lx[i].cls!=ShaderReflection::SsboRW)
      continue;
    if(bindings.array & (1u << lx[i].layout))
      continue;

    uint32_t at = uint32_t(-1);
    switch(stage) {
      case ShaderReflection::None:
      case ShaderReflection::Control:
      case ShaderReflection::Evaluate:
      case ShaderReflection::Geometry:
        break;
      case ShaderReflection::Task:
        at = mtl[i].bindTs;
        break;
      case ShaderReflection::Mesh:
        at = mtl[i].bindMs;
        break;
      case ShaderReflection::Vertex:
        at = mtl[i].bindVs;
        break;
      case ShaderReflection::Fragment:
        at = mtl[i].bindFs;
        break;
      case ShaderReflection::Compute:
        at = mtl[i].bindCs;
        break;
      }
    if(at==uint32_t(-1))
      continue;

    auto* data = reinterpret_cast<const MtBuffer*>(bindings.data[i]);
    ret[at] = data!=nullptr ? uint32_t(data->size - bindings.offset[i]) : 0;
    }
  }

void MtCommandBuffer::setViewport(const Rect &r) {
  MTL::Viewport v = {};
  v.originX = r.x;
  v.originY = r.y;
  v.width   = r.w;
  v.height  = r.h;
  v.znear   = 0;
  v.zfar    = 1;

  encDraw->setViewport(v);
  }

void MtCommandBuffer::setScissor(const Rect& r) {
  int x0 = std::max(0,r.x), y0 = std::max(0,r.y);
  int w  = (r.x+r.w)-x0, h = (r.y+r.h)-y0;

  MTL::ScissorRect v = {};
  v.x      = x0;
  v.y      = y0;
  v.width  = w;
  v.height = h;
  encDraw->setScissorRect(v);
  }

void MtCommandBuffer::setDebugMarker(std::string_view tag) {
  activeLabel = tag;

  MTL::CommandEncoder* enc = nullptr;
  if(encDraw!=nullptr)
    enc = encDraw.get();
  if(encComp!=nullptr)
    enc = encComp.get();
  if(encBlit!=nullptr)
    enc = encBlit.get();
  if(encAs!=nullptr)
    enc = encAs.get();

  if(enc==nullptr) {
    return;
    }

  if(isDbgRegion) {
    enc->popDebugGroup();
    isDbgRegion = false;
    }

  if(!tag.empty()) {
    auto pool = NsPtr<NS::AutoreleasePool>::init();
    char buf[128] = {};
    std::snprintf(buf, sizeof(buf), "%.*s", int(tag.size()), tag.data());
    auto str = NsPtr<NS::String>(NS::String::string(buf,NS::UTF8StringEncoding));
    str->retain();

    enc->pushDebugGroup(str.get());
    isDbgRegion = true;
    }
  }

void MtCommandBuffer::implSetDebugLabel() {
  if(activeLabel.empty())
    return;

  MTL::CommandEncoder* enc = nullptr;
  if(encDraw!=nullptr)
    enc = encDraw.get();
  if(encComp!=nullptr)
    enc = encComp.get();
  if(encBlit!=nullptr)
    enc = encBlit.get();
  if(encAs!=nullptr)
    enc = encAs.get();

  if(enc==nullptr) {
    return;
    }

  auto pool = NsPtr<NS::AutoreleasePool>::init();
  char buf[128] = {};
  std::snprintf(buf, sizeof(buf), "%s", activeLabel.c_str());
  if(enc->label()!=nullptr) {
    std::snprintf(buf, sizeof(buf), "%s & %s", enc->label()->cString(NS::UTF8StringEncoding), activeLabel.c_str());
    }
  auto str = NsPtr<NS::String>(NS::String::string(buf,NS::UTF8StringEncoding));
  str->retain();
  enc->setLabel(str.get());

  if(isDbgRegion)
    enc->popDebugGroup();
  enc->pushDebugGroup(str.get());
  isDbgRegion = true;
  }

bool MtCommandBuffer::useResource(const MtDescriptorArray& arr, ShaderReflection::Stage stage) {
  for(auto i:usedResources)
    if(i==&arr)
      return true;

  if(encComp!=nullptr)
    arr.useResource(*encComp, ShaderReflection::Compute);
  else if(encDraw!=nullptr)
    arr.useResource(*encDraw, stage);
  usedResources.push_back(&arr);
  return false;
  }

bool MtCommandBuffer::useResource(const MtTopAccelerationStructure& tlas, ShaderReflection::Stage stage) {
  for(auto i:usedResources)
    if(i==&tlas)
      return true;

  if(encComp!=nullptr)
    tlas.useResource(*encComp, ShaderReflection::Compute);
  else if(encDraw!=nullptr)
    tlas.useResource(*encDraw, stage);
  usedResources.push_back(&tlas);
  return false;
  }

void MtCommandBuffer::clearUseResource() {
  usedResources.reserve(usedResources.capacity());
  usedResources.clear();
  }

void MtCommandBuffer::draw(const AbstractGraphicsApi::Buffer* ivbo, size_t stride, size_t offset, size_t vertexCount,
                           size_t firstInstance, size_t instanceCount) {
  T_SKIP_PASS();
  auto* vbo = reinterpret_cast<const MtBuffer*>(ivbo);

  if(T_UNLIKELY(stride!=vboStride)) {
    auto& px   = *curDrawPipeline;
    auto& inst = px.inst(curFbo,px.defaultStride);
    encDraw->setRenderPipelineState(&inst);
    }

  if(T_LIKELY(vbo!=nullptr)) {
    encDraw->setVertexBuffer(vbo->impl.get(),0,curVboId);
    }

  implSetUniforms(S_Graphics);
  implSetPushData(S_Graphics);
  T_PROFILE_DRAW();
  encDraw->drawPrimitives(topology,offset,vertexCount,instanceCount,firstInstance);
  }

void MtCommandBuffer::drawIndexed(const AbstractGraphicsApi::Buffer* ivbo, size_t stride, size_t voffset,
                                  const AbstractGraphicsApi::Buffer& iibo, Detail::IndexClass icls, size_t ioffset, size_t isize,
                                  size_t firstInstance, size_t instanceCount) {
  T_SKIP_PASS();
  auto*    vbo     = reinterpret_cast<const MtBuffer*>(ivbo);
  auto&    ibo     = reinterpret_cast<const MtBuffer&>(iibo);
  auto     iboType = nativeFormat(icls);
  uint32_t mul     = sizeofIndex(icls);

  if(T_UNLIKELY(stride!=vboStride)) {
    auto& px   = *curDrawPipeline;
    auto& inst = px.inst(curFbo,px.defaultStride);
    encDraw->setRenderPipelineState(&inst);
    }

  if(T_LIKELY(vbo!=nullptr)) {
    encDraw->setVertexBuffer(vbo->impl.get(),0,curVboId);
    }
  implSetUniforms(S_Graphics);
  implSetPushData(S_Graphics);
  T_PROFILE_DRAW();
  encDraw->drawIndexedPrimitives(topology,isize,iboType,ibo.impl.get(),
                                 ioffset*mul,instanceCount,voffset,firstInstance);
  }

void MtCommandBuffer::drawIndirect(const AbstractGraphicsApi::Buffer& indirect, size_t offset) {
  T_SKIP_PASS();
  implSetUniforms(S_Graphics);
  implSetPushData(S_Graphics);
  auto& ind = reinterpret_cast<const MtBuffer&>(indirect);
  T_PROFILE_DRAW();
  encDraw->drawPrimitives(topology, ind.impl.get(), offset);
  }

void MtCommandBuffer::drawIndexedIndirect(const AbstractGraphicsApi::Buffer& iibo, Detail::IndexClass cls,
                                          const AbstractGraphicsApi::Buffer& indirect, size_t offset) {
  T_SKIP_PASS();
  auto& ibo = reinterpret_cast<const MtBuffer&>(iibo);
  auto& ind = reinterpret_cast<const MtBuffer&>(indirect);
  implSetUniforms(S_Graphics);
  implSetPushData(S_Graphics);
  T_PROFILE_DRAW();
  encDraw->drawIndexedPrimitives(topology, nativeFormat(cls), ibo.impl.get(), 0, ind.impl.get(), offset);
  }

void MtCommandBuffer::dispatchMesh(size_t x, size_t y, size_t z) {
  T_SKIP_PASS();
  if(x==0 || y==0 || z==0)
    return; // validation warning
  implSetUniforms(S_Graphics);
  implSetPushData(S_Graphics);
  // NOTE: for taskless pipeline `localSize` must be zero
  T_PROFILE_DRAW();
  encDraw->drawMeshThreadgroups(MTL::Size(x,y,z), localSize, localSizeMesh);
  }

void MtCommandBuffer::dispatchMeshIndirect(const AbstractGraphicsApi::Buffer& indirect, size_t offset) {
  T_SKIP_PASS();
  implSetUniforms(S_Graphics);
  implSetPushData(S_Graphics);
  auto& ind = reinterpret_cast<const MtBuffer&>(indirect);
  T_PROFILE_DRAW();
  encDraw->drawMeshThreadgroups(ind.impl.get(), offset, localSize, localSizeMesh);
  }

void MtCommandBuffer::dispatch(size_t x, size_t y, size_t z) {
  T_SKIP_PASS();
  if(x==0 || y==0 || z==0)
    return; // validation warning
  T_PROFILE_DISPATCH();
  implSetUniforms(S_Compute);
  implSetPushData(S_Compute);
  encComp->dispatchThreadgroups(MTL::Size(x,y,z), localSize);
  }

void MtCommandBuffer::dispatchIndirect(const AbstractGraphicsApi::Buffer& indirect, size_t offset) {
  T_SKIP_PASS();
  T_PROFILE_DISPATCH();
  implSetUniforms(S_Compute);
  implSetPushData(S_Compute);
  auto& ind = reinterpret_cast<const MtBuffer&>(indirect);
  encComp->dispatchThreadgroups(ind.impl.get(), offset, localSize);
  }

void MtCommandBuffer::setBuffer(const MtPipelineLay::MTLBind& mtl, MTL::Buffer* buf, size_t offset) {
  if(mtl.bindTs!=uint32_t(-1)) {
    encDraw->setObjectBuffer(buf,offset,mtl.bindTs);
    }
  if(mtl.bindMs!=uint32_t(-1)) {
    encDraw->setMeshBuffer(buf,offset,mtl.bindMs);
    }
  if(mtl.bindVs!=uint32_t(-1)) {
    encDraw->setVertexBuffer(buf,offset,mtl.bindVs);
    }
  if(mtl.bindFs!=uint32_t(-1)) {
    encDraw->setFragmentBuffer(buf,offset,mtl.bindFs);
    }
  if(mtl.bindCs!=uint32_t(-1)) {
    encComp->setBuffer(buf,offset,mtl.bindCs);
    }
  }

void MtCommandBuffer::setTexture(const MtPipelineLay::MTLBind& mtl, MTL::Texture* tex, MTL::SamplerState* ss) {
  if(mtl.bindTs!=uint32_t(-1))
    encDraw->setObjectTexture(tex,mtl.bindTs);
  if(mtl.bindTsSmp!=uint32_t(-1))
    encDraw->setObjectSamplerState(ss,mtl.bindTsSmp);

  if(mtl.bindMs!=uint32_t(-1))
    encDraw->setMeshTexture(tex,mtl.bindMs);
  if(mtl.bindMsSmp!=uint32_t(-1))
    encDraw->setMeshSamplerState(ss,mtl.bindMsSmp);

  if(mtl.bindVs!=uint32_t(-1))
    encDraw->setVertexTexture(tex,mtl.bindVs);
  if(mtl.bindVsSmp!=uint32_t(-1))
    encDraw->setVertexSamplerState(ss,mtl.bindVsSmp);

  if(mtl.bindFs!=uint32_t(-1))
    encDraw->setFragmentTexture(tex,mtl.bindFs);
  if(mtl.bindFsSmp!=uint32_t(-1))
    encDraw->setFragmentSamplerState(ss,mtl.bindFsSmp);

  if(mtl.bindCs!=uint32_t(-1))
    encComp->setTexture(tex,mtl.bindCs);
  if(mtl.bindCsSmp!=uint32_t(-1))
    encComp->setSamplerState(ss,mtl.bindCsSmp);
  }

void MtCommandBuffer::setImage(const MtPipelineLay::MTLBind& mtl, MTL::Texture* tex, MTL::Buffer* atom) {
  if(mtl.bindTs!=uint32_t(-1))
    encDraw->setObjectTexture(tex,mtl.bindTs);
  if(mtl.bindTsSmp!=uint32_t(-1))
    encDraw->setObjectBuffer(atom,0,mtl.bindTsSmp);

  if(mtl.bindMs!=uint32_t(-1))
    encDraw->setMeshTexture(tex,mtl.bindMs);
  if(mtl.bindMsSmp!=uint32_t(-1))
    encDraw->setMeshBuffer(atom,0,mtl.bindMsSmp);

  if(mtl.bindVs!=uint32_t(-1))
    encDraw->setVertexTexture(tex,mtl.bindVs);
  if(mtl.bindVsSmp!=uint32_t(-1))
    encDraw->setVertexBuffer(atom,0,mtl.bindVsSmp);

  if(mtl.bindFs!=uint32_t(-1))
    encDraw->setFragmentTexture(tex,mtl.bindFs);
  if(mtl.bindFsSmp!=uint32_t(-1))
    encDraw->setFragmentBuffer(atom,0,mtl.bindFsSmp);

  if(mtl.bindCs!=uint32_t(-1))
    encComp->setTexture(tex,mtl.bindCs);
  if(mtl.bindCsSmp!=uint32_t(-1))
    encComp->setBuffer(atom,0,mtl.bindCsSmp);
  }

void MtCommandBuffer::setTlas(const MtPipelineLay::MTLBind& mtl, MTL::AccelerationStructure* as) {
  if(mtl.bindTs!=uint32_t(-1)) {
    // not suported?
    // encDraw->setObjectAccelerationStructure(as,mtl.bindTs);
    }
  if(mtl.bindMs!=uint32_t(-1)) {
    // not suported?
    // encDraw->setMeshAccelerationStructure(as,mtl.bindMs);
    }
  if(mtl.bindVs!=uint32_t(-1)) {
    encDraw->setVertexAccelerationStructure(as,mtl.bindVs);
    }
  if(mtl.bindFs!=uint32_t(-1)) {
    encDraw->setFragmentAccelerationStructure(as,mtl.bindFs);
    }
  if(mtl.bindCs!=uint32_t(-1)) {
    encComp->setAccelerationStructure(as,mtl.bindCs);
    }
  }

void MtCommandBuffer::setBindless(const MtPipelineLay::MTLBind& mtl, MTL::Buffer* buf, size_t numRes) {
  if(mtl.bindTs!=uint32_t(-1)) {
    encDraw->setObjectBuffer(buf,0,mtl.bindTs);
    }
  if(mtl.bindMs!=uint32_t(-1)) {
    encDraw->setMeshBuffer(buf,0,mtl.bindMs);
    }
  if(mtl.bindVs!=uint32_t(-1)) {
    encDraw->setVertexBuffer(buf,0,mtl.bindVs);
    }
  if(mtl.bindFs!=uint32_t(-1)) {
    encDraw->setFragmentBuffer(buf,0,mtl.bindFs);
    }
  if(mtl.bindCs!=uint32_t(-1)) {
    encComp->setBuffer(buf,0,mtl.bindCs);
    }

  // samplers
  uint32_t shift = uint32_t(numRes * sizeof(MTL::ResourceID));
  shift  = ((shift+16-1)/16)*16;

  if(mtl.bindTsSmp!=uint32_t(-1)) {
    encDraw->setObjectBuffer(buf,shift,mtl.bindTsSmp);
    }
  if(mtl.bindMsSmp!=uint32_t(-1)) {
    encDraw->setMeshBuffer(buf,shift,mtl.bindMsSmp);
    }
  if(mtl.bindVsSmp!=uint32_t(-1)) {
    encDraw->setVertexBuffer(buf,shift,mtl.bindVsSmp);
    }
  if(mtl.bindFsSmp!=uint32_t(-1)) {
    encDraw->setFragmentBuffer(buf,shift,mtl.bindFsSmp);
    }
  if(mtl.bindCsSmp!=uint32_t(-1)) {
    encComp->setBuffer(buf,shift,mtl.bindCsSmp);
    }
  }

void MtCommandBuffer::generateMipmap(AbstractGraphicsApi::Texture &image,
                                     uint32_t /*texWidth*/, uint32_t /*texHeight*/,
                                     uint32_t /*mipLevels*/) {
  setEncoder(E_Blit,nullptr);
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  if(gpuProfile) gpuProfile->label(profilePass,activeLabel);
#endif

  auto& t = reinterpret_cast<MtTexture&>(image);
  encBlit->generateMipmaps(t.impl.get());
  }

void MtCommandBuffer::setPipeline(AbstractGraphicsApi::Pipeline &p) {
  auto& px   = reinterpret_cast<MtPipeline&>(p);
  auto& inst = px.inst(curFbo,px.defaultStride);

  if(curFbo.depthFormat!=MTL::PixelFormatInvalid)
    encDraw->setDepthStencilState(px.depthStZ.get()); else
    encDraw->setDepthStencilState(px.depthStNoZ.get());
  encDraw->setRenderPipelineState(&inst);
  encDraw->setCullMode(px.cullMode);

  topology        = px.topology;
  curDrawPipeline = &px;
  vboStride       = px.defaultStride;
  curLay          = &px.lay;
  curVboId        = px.lay.vboIndex;
  localSize       = px.localSize;
  localSizeMesh   = px.localSizeMesh;

  bindings.durty  = true;
  pushData.durty  = true;
  }

void MtCommandBuffer::buildTlas(AbstractGraphicsApi::AccelerationStructure& as, const AbstractGraphicsApi::Buffer* instances,
                                size_t count) {
  // An encoder of its own; Metal orders it before the encoders that bind the structure later in this command buffer
  // (tracked resources), and they make its BLAS resident by the list its instances index (useResource).
  auto& tlas = reinterpret_cast<MtTopAccelerationStructure&>(as);
  auto  pool = NsPtr<NS::AutoreleasePool>::init();
  auto* ibo  = instances!=nullptr ? reinterpret_cast<const MtBuffer*>(instances)->impl.get() : nullptr;
  auto  desc = tlas.buildDesc(ibo, ibo!=nullptr ? count : 0);
  setEncoder(E_As, nullptr);
  encAs->buildAccelerationStructure(tlas.impl.get(), desc.get(), tlas.scratch.get(), 0);
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  if(gpuProfile)
    gpuProfile->label(profilePass, activeLabel);
#endif
  }

void MtCommandBuffer::upscale(AbstractGraphicsApi::Texture& src, AbstractGraphicsApi::Texture& dst) {
  T_SKIP_PASS();
  // MetalFX encodes its own passes: no encoder may be open on the command buffer
  setEncoder(E_None,nullptr);

  auto& s      = reinterpret_cast<MtTexture&>(src);
  auto& d      = reinterpret_cast<MtTexture&>(dst);
  auto& scaler = device.spatialScaler(*s.impl, *d.impl);
  scaler.setInputContentWidth (s.impl->width());
  scaler.setInputContentHeight(s.impl->height());
  scaler.setColorTexture (s.impl.get());
  scaler.setOutputTexture(d.impl.get());
  scaler.encodeToCommandBuffer(impl.get());
  }

void MtCommandBuffer::upscaleTemporal(AbstractGraphicsApi::Texture& color, AbstractGraphicsApi::Texture& depth,
                                      AbstractGraphicsApi::Texture& motion, AbstractGraphicsApi::Texture& dst,
                                      const TemporalUpscaleDesc& desc, AbstractGraphicsApi::Texture* reactive) {
  T_SKIP_PASS();
  // MetalFX encodes its own passes: no encoder may be open on the command buffer
  setEncoder(E_None,nullptr);

  auto& c      = reinterpret_cast<MtTexture&>(color);
  auto& z      = reinterpret_cast<MtTexture&>(depth);
  auto& m      = reinterpret_cast<MtTexture&>(motion);
  auto& d      = reinterpret_cast<MtTexture&>(dst);
  MTL::Texture* r = (reactive!=nullptr) ? reinterpret_cast<MtTexture&>(*reactive).impl.get() : nullptr;
  auto& scaler = device.temporalScaler(*c.impl, *z.impl, *m.impl, *d.impl, r);
  scaler.setInputContentWidth (desc.inputW>0 ? desc.inputW : c.impl->width());
  scaler.setInputContentHeight(desc.inputH>0 ? desc.inputH : c.impl->height());
  scaler.setColorTexture (c.impl.get());
  scaler.setDepthTexture (z.impl.get());
  scaler.setMotionTexture(m.impl.get());
  scaler.setOutputTexture(d.impl.get());
  if(r!=nullptr && device.supportsTemporalReactive())
    scaler.setReactiveMaskTexture(r);
  scaler.setJitterOffsetX(desc.jitterX);
  scaler.setJitterOffsetY(desc.jitterY);
  scaler.setMotionVectorScaleX(desc.motionScaleX);
  scaler.setMotionVectorScaleY(desc.motionScaleY);
  scaler.setReset(desc.reset);
  scaler.setDepthReversed(desc.depthReversed);
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  // its encoders take no sample buffers: a row of its own, timed by the gap between its neighbours
  if(gpuProfile)
    gpuProfile->external("metalfx",activeLabel);
#endif
  scaler.encodeToCommandBuffer(impl.get());
  }

void MtCommandBuffer::copy(AbstractGraphicsApi::Buffer& dest, size_t offset,
                           AbstractGraphicsApi::Texture& src, uint32_t width, uint32_t height, uint32_t mip) {
  setEncoder(E_Blit,nullptr);
#if defined(OPENGOTHIC_ENABLE_FRAME_PROFILE) && OPENGOTHIC_ENABLE_FRAME_PROFILE
  if(gpuProfile) gpuProfile->label(profilePass,activeLabel);
#endif

  auto& s = reinterpret_cast<MtTexture&>(src);
  auto& d = reinterpret_cast<MtBuffer&> (dest);
  const uint32_t bpp = s.bitCount()/8;

  encBlit->copyFromTexture(s.impl.get(), 0,mip,
                           MTL::Origin(0,0,0),MTL::Size(width,height,1),
                           d.impl.get(),
                           offset, bpp*width,bpp*width*height);
  }

#endif
