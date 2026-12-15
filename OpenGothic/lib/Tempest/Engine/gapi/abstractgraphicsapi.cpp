#include "abstractgraphicsapi.h"

#include <Tempest/Except>

using namespace Tempest;

static Sampler mkTrillinear() {
  Sampler s;
  s.anisotropic = false;
  return s;
  }

static Sampler mkNearest() {
  Sampler s;
  s.minFilter   = Filter::Nearest;
  s.magFilter   = Filter::Nearest;
  s.mipFilter   = Filter::Nearest;
  s.anisotropic = false;
  return s;
  }

static Sampler mkBilinear() {
  Sampler s;
  s.minFilter   = Filter::Linear;
  s.magFilter   = Filter::Linear;
  s.mipFilter   = Filter::Nearest;
  s.anisotropic = false;
  return s;
  }

const Sampler& Sampler::anisotrophy() {
  static Sampler s = Sampler();
  return s;
  }

const Sampler& Sampler::bilinear() {
  static Sampler s = mkBilinear();
  return s;
  }

const Sampler& Sampler::trillinear() {
  static Sampler s = mkTrillinear();
  return s;
  }

const Sampler& Sampler::nearest() {
  static Sampler s = mkNearest();
  return s;
  }

bool AbstractGraphicsApi::Props::hasSamplerFormat(TextureFormat f) const {
  uint64_t  m = uint64_t(1) << uint64_t(f);
  return (smpFormat&m)!=0;
  }

bool AbstractGraphicsApi::Props::hasAttachFormat(TextureFormat f) const {
  uint64_t  m = uint64_t(1) << uint64_t(f);
  return (attFormat&m)!=0;
  }

bool AbstractGraphicsApi::Props::hasDepthFormat(TextureFormat f) const {
  uint64_t  m = uint64_t(1) << uint64_t(f);
  return (dattFormat&m)!=0;
  }

bool AbstractGraphicsApi::Props::hasStorageFormat(TextureFormat f) const {
  uint64_t  m = uint64_t(1) << uint64_t(f);
  return (storFormat&m)!=0;
  }

bool AbstractGraphicsApi::Props::hasAtomicFormat(TextureFormat f) const {
  uint64_t  m = uint64_t(1) << uint64_t(f);
  return (atomFormat&m)!=0;
  }

void AbstractGraphicsApi::CommandBuffer::begin(Detail::SyncHint) {
  begin();
  }

void AbstractGraphicsApi::CommandBuffer::setGraphicsDescriptorArrayReuse(bool) {
  }

void AbstractGraphicsApi::CommandBuffer::setPushData(const void* data, size_t size) {
  throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension);
  }

void AbstractGraphicsApi::CommandBuffer::setDebugMarker(std::string_view tag) {
  (void)tag;
  }

void AbstractGraphicsApi::CommandBuffer::aliasBarrier() {
  }

void AbstractGraphicsApi::CommandBuffer::forkAsyncCompute(CommandBuffer& /*asyncCmd*/) {
  }

void AbstractGraphicsApi::CommandBuffer::joinAsyncCompute() {
  }

void AbstractGraphicsApi::CommandBuffer::upscale(Texture& /*src*/, Texture& /*dst*/) {
  throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension);
  }

void AbstractGraphicsApi::CommandBuffer::upscaleTemporal(Texture& /*color*/, Texture& /*depth*/, Texture& /*motion*/,
                                                         Texture& /*dst*/, const TemporalUpscaleDesc& /*desc*/,
                                                         Texture* /*reactive*/) {
  throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension);
  }

void AbstractGraphicsApi::CommandBuffer::dispatchMesh(size_t x, size_t y, size_t z) {
  throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension);
  }

void AbstractGraphicsApi::CommandBuffer::dispatchMeshIndirect(const Buffer& indirect, size_t offset) {
  throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension);
  }

AbstractGraphicsApi::AttachmentMemReq AbstractGraphicsApi::attachmentMemReq(Device* /*d*/, TextureFormat /*frm*/,
                                                                            uint32_t /*w*/, uint32_t /*h*/) const {
  return {};
  }

AbstractGraphicsApi::PTransientHeap AbstractGraphicsApi::createTransientHeap(Device* /*d*/, size_t /*byteSize*/,
                                                                             uint32_t /*memoryTypeBits*/) {
  return {};
  }

AbstractGraphicsApi::PTexture AbstractGraphicsApi::createAliasedTexture(Device* /*d*/, TransientHeap& /*heap*/,
                                                                        size_t /*offset*/, TextureFormat /*frm*/,
                                                                        uint32_t /*w*/, uint32_t /*h*/) {
  return {};
  }

AbstractGraphicsApi::PRtAs AbstractGraphicsApi::createBottomAccelerationStruct(Device* d, const RtGeometry* geom, size_t geomSize) {
  throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension);
  }

AbstractGraphicsApi::PRtAs AbstractGraphicsApi::createTopAccelerationStruct(Device* d, const RtInstance* geom, AccelerationStructure*const* as, size_t geomSize) {
  throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension);
  }

AbstractGraphicsApi::PRtAs AbstractGraphicsApi::createTopAccelerationStruct(Device* d, size_t capacity) {
  throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension);
  }

size_t AbstractGraphicsApi::rtInstanceSize() const {
  throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension);
  }

void AbstractGraphicsApi::packRtInstance(Device* d, AccelerationStructure& tlas, const RtInstance& inst,
                                         AccelerationStructure* as, void* slot) {
  throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension);
  }

void AbstractGraphicsApi::CommandBuffer::buildTlas(AccelerationStructure& /*tlas*/, const Buffer* /*instances*/, size_t /*count*/) {
  throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension);
  }

bool Detail::Bindings::operator ==(const Bindings &other) const {
  for(size_t i=0; i<MaxBindings; ++i) {
    if(data[i]!=other.data[i])
      return false;
    if(smp[i]!=other.smp[i])
      return false;
    if(offset[i]!=other.offset[i])
      return false;
    }
  return array==other.array;
  }

bool Detail::Bindings::operator !=(const Bindings &other) const {
  return !(*this==other);
  }

bool Detail::Bindings::contains(const AbstractGraphicsApi::NoCopy* res) const {
  for(size_t i=0; i<MaxBindings; ++i)
    if(data[i]==res)
      return true;
  return false;
  }

std::shared_ptr<AbstractGraphicsApi::Fence> AbstractGraphicsApi::submit(Device* d, CommandBuffer* cmd)  {
  throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension);
  }

NonUniqResId AbstractGraphicsApi::Swapchain::syncId() const {
  return NonUniqResId(0x1);
  }

void AbstractGraphicsApi::DescArray::setTexture(size_t, Texture*) {
  throw std::system_error(Tempest::GraphicsErrc::UnsupportedExtension,"descriptor array updates");
  }

AbstractGraphicsApi::CommandBuffer* AbstractGraphicsApi::createComputeCommandBuffer(Device* d) {
  return createCommandBuffer(d);
  }

AbstractGraphicsApi::PTexture AbstractGraphicsApi::createTextureAsync(Device* d, const Pixmap& p, TextureFormat frm, uint32_t mips) {
  return createTexture(d,p,frm,mips);
  }
