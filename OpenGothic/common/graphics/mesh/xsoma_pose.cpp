#include "xsoma_pose.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

#include "animmath.h"
#include "animsample.h"
#include "ikmath.h"
#include "resources.h"
#include "skeleton.h"

using namespace Tempest;

namespace {

asset::AnimationSample sampleFromLocalMatrix(const Matrix4x4& local) {
  asset::AnimationSample out{};
  const Vec3 p = IkMath::position(local);
  if(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z))
    out.position = asset::Vec3(p.x, p.y, p.z);

  // OpenGothic AnimSample stores the conjugate quaternion relative to column-vector rotation matrices.
  IkMath::Quat q = IkMath::toQuat(IkMath::transpose(IkMath::rotationOf(local)));
  const float len2 = q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z;
  if(std::isfinite(len2) && len2 > 1e-12f) {
    const float invLen = 1.f / std::sqrt(len2);
    out.rotation = asset::Quat(q.w * invLen, q.x * invLen, q.y * invLen, q.z * invLen);
    } else {
    out.rotation = asset::Quat(1.f, 0.f, 0.f, 0.f);
    }
  return out;
  }

float quinticEase(float u) {
  u = std::clamp(u, 0.f, 1.f);
  return u * u * u * (10.f - 15.f * u + 6.f * u * u);
  }

constexpr size_t alignUp(size_t value, size_t alignment) noexcept {
  return (value + (alignment - 1)) & ~(alignment - 1);
  }

} // namespace

struct XsomaPose::SharedSkeletonData final {
  size_t                                       numBones          = 0;
  size_t                                       rootBoneIdx       = size_t(-1);
  size_t                                       hipsBoneIdx       = size_t(-1);
  bool                                         hasSkelWeaponBone = false;
  std::array<asset::AnimationSample, MaxBones> bindSamples{};
  std::array<uint8_t, MaxBones>                upperBodyMask{};
  };

struct XsomaPose::GroundIkState final {
  FootIk ik;
  Lean   lean;
  };

struct XsomaPose::ReactionIkState final {
  Gaze   gaze;
  Flinch flinch;
  Reach  reach;
  };

size_t XsomaPose::sharedSkeletonDataBytes() noexcept {
  return sizeof(SharedSkeletonData);
  }

const void* XsomaPose::sharedDataPtr() const noexcept {
  return sharedData.get();
  }

std::shared_ptr<const void> XsomaPose::retainSharedSkeletonData(const Skeleton* sk) {
  return cachedSharedData(sk);
  }

XsomaPose::SharedSkeletonProbe XsomaPose::probeSharedSkeletonData(const Skeleton* sk) {
  SharedSkeletonProbe out{};
  const auto data = cachedSharedData(sk);
  if(!data)
    return out;
  out.ptr      = data.get();
  out.numBones = data->numBones;
  if(data->numBones > 1) {
    out.sample1    = data->bindSamples[1];
    out.upperMask1 = data->upperBodyMask[1];
    }
  return out;
  }

std::shared_ptr<const XsomaPose::SharedSkeletonData> XsomaPose::cachedSharedData(const Skeleton* sk) {
  if(sk == nullptr || sk->nodes.empty())
    return nullptr;
  return sk->xsomaSharedCache().getOrBuild<SharedSkeletonData>([sk](size_t& outBytes) {
    auto         data = std::make_shared<SharedSkeletonData>();
    const size_t n    = std::min(sk->nodes.size(), MaxBones);
    data->numBones    = n;
    data->hipsBoneIdx = sk->findNode("Hips");
    if(data->hipsBoneIdx >= n)
      data->hipsBoneIdx = sk->findRole(BoneRole::Pelvis);
    data->rootBoneIdx = sk->findRole(BoneRole::Root);
    if(data->rootBoneIdx >= n)
      data->rootBoneIdx = sk->findNode("Root");
    if(data->rootBoneIdx >= n && !sk->rootNodes.empty())
      data->rootBoneIdx = sk->rootNodes[0];
    data->hasSkelWeaponBone = (sk->findNode("ZS_RIGHTHAND") < sk->nodes.size());
    for(size_t i = 0; i < n; ++i)
      data->bindSamples[i] = sampleFromLocalMatrix(sk->nodes[i].tr);
    buildSubtreeMask(*sk, n, "Spine1", true, data->upperBodyMask.data());
    outBytes = sizeof(SharedSkeletonData);
    return data;
    });
  }

const asset::AnimationSample* XsomaPose::bindSamplesData() const noexcept {
  return sharedData ? sharedData->bindSamples.data() : nullptr;
  }

const uint8_t* XsomaPose::upperBodyMaskData() const noexcept {
  return sharedData ? sharedData->upperBodyMask.data() : nullptr;
  }

bool XsomaPose::isUpperBodyBone(size_t bone) const {
  return bone < numBones && sharedData != nullptr && sharedData->upperBodyMask[bone] != 0;
  }

XsomaPose::BlendPtr::~BlendPtr() = default;

XsomaPose::BlendPtr::BlendPtr(const BlendPtr& other)
  : ptr((other.ptr && other.prepared) ? std::make_unique<AnimBlend>(*other.ptr) : nullptr),
    prepared(other.ptr && other.prepared) {
  }

XsomaPose::BlendPtr& XsomaPose::BlendPtr::operator=(const BlendPtr& other) {
  if(this == &other)
    return *this;
  if(!other.ptr || !other.prepared) {
    if(ptr)
      ptr->reset(0);
    prepared = false;
    return *this;
    }
  if(ptr) {
    *ptr = *other.ptr;
    } else {
    ptr = std::make_unique<AnimBlend>(*other.ptr);
    }
  prepared = true;
  return *this;
  }

XsomaPose::BlendPtr::BlendPtr(BlendPtr&& other) noexcept
  : ptr(std::move(other.ptr)),
    prepared(other.prepared) {
  other.prepared = false;
  }

XsomaPose::BlendPtr& XsomaPose::BlendPtr::operator=(BlendPtr&& other) noexcept {
  if(this == &other)
    return *this;
  ptr      = std::move(other.ptr);
  prepared = other.prepared;
  other.prepared = false;
  return *this;
  }

void XsomaPose::BlendPtr::reset() noexcept {
  ptr.reset();
  prepared = false;
  }

AnimBlend& XsomaPose::BlendPtr::ensure() {
  if(!ptr)
    ptr = std::make_unique<AnimBlend>();
  return *ptr;
  }

size_t XsomaPose::groundIkStateBytes() noexcept {
  return sizeof(GroundIkState);
  }

XsomaPose::GroundIkPtr::~GroundIkPtr() = default;

XsomaPose::GroundIkPtr::GroundIkPtr(const GroundIkPtr& other)
  : ptr(other.ptr ? std::make_unique<GroundIkState>(*other.ptr) : nullptr) {
  }

XsomaPose::GroundIkPtr& XsomaPose::GroundIkPtr::operator=(const GroundIkPtr& other) {
  if(this == &other)
    return *this;
  if(!other.ptr) {
    ptr.reset();
    } else if(ptr) {
    *ptr = *other.ptr;
    } else {
    ptr = std::make_unique<GroundIkState>(*other.ptr);
    }
  return *this;
  }

XsomaPose::GroundIkPtr::GroundIkPtr(GroundIkPtr&&) noexcept = default;
XsomaPose::GroundIkPtr& XsomaPose::GroundIkPtr::operator=(GroundIkPtr&&) noexcept = default;

void XsomaPose::GroundIkPtr::reset() noexcept {
  ptr.reset();
  }

XsomaPose::GroundIkState& XsomaPose::GroundIkPtr::ensure() {
  if(!ptr)
    ptr = std::make_unique<GroundIkState>();
  return *ptr;
  }

size_t XsomaPose::reactionIkStateBytes() noexcept {
  return sizeof(ReactionIkState);
  }

XsomaPose::ReactionIkPtr::~ReactionIkPtr() = default;

XsomaPose::ReactionIkPtr::ReactionIkPtr(const ReactionIkPtr& other)
  : ptr(other.ptr ? std::make_unique<ReactionIkState>(*other.ptr) : nullptr) {
  }

XsomaPose::ReactionIkPtr& XsomaPose::ReactionIkPtr::operator=(const ReactionIkPtr& other) {
  if(this == &other)
    return *this;
  if(!other.ptr) {
    ptr.reset();
    } else if(ptr) {
    *ptr = *other.ptr;
    } else {
    ptr = std::make_unique<ReactionIkState>(*other.ptr);
    }
  return *this;
  }

XsomaPose::ReactionIkPtr::ReactionIkPtr(ReactionIkPtr&&) noexcept = default;
XsomaPose::ReactionIkPtr& XsomaPose::ReactionIkPtr::operator=(ReactionIkPtr&&) noexcept = default;

void XsomaPose::ReactionIkPtr::reset() noexcept {
  ptr.reset();
  }

XsomaPose::ReactionIkState& XsomaPose::ReactionIkPtr::ensure() {
  if(!ptr)
    ptr = std::make_unique<ReactionIkState>();
  return *ptr;
  }

struct XsomaPose::ReturnState final {
  Animation::Sequence                 seq;
  AnimBlend                           blend;
  std::vector<asset::AnimationSample> raw;
  std::vector<asset::AnimationSample> shown;
  std::vector<asset::AnimationSample> prevPostIk;

  ReturnState() = default;
  ~ReturnState() = default;
  ReturnState(const ReturnState& other)
    : seq(other.seq),
      blend(other.blend),
      raw(other.raw),
      shown(other.shown),
      prevPostIk(other.prevPostIk) {
    blend.rebindSequence(&other.seq, &seq);
    }
  ReturnState& operator=(const ReturnState& other) {
    if(this == &other)
      return *this;
    seq        = other.seq;
    blend      = other.blend;
    raw        = other.raw;
    shown      = other.shown;
    prevPostIk = other.prevPostIk;
    blend.rebindSequence(&other.seq, &seq);
    return *this;
    }
  ReturnState(ReturnState&& other) noexcept
    : seq(std::move(other.seq)),
      blend(std::move(other.blend)),
      raw(std::move(other.raw)),
      shown(std::move(other.shown)),
      prevPostIk(std::move(other.prevPostIk)) {
    blend.rebindSequence(&other.seq, &seq);
    }
  ReturnState& operator=(ReturnState&& other) noexcept {
    if(this == &other)
      return *this;
    seq        = std::move(other.seq);
    blend      = std::move(other.blend);
    raw        = std::move(other.raw);
    shown      = std::move(other.shown);
    prevPostIk = std::move(other.prevPostIk);
    blend.rebindSequence(&other.seq, &seq);
    return *this;
    }
  };

XsomaPose::ReturnPtr::ReturnPtr() = default;
XsomaPose::ReturnPtr::~ReturnPtr() = default;

XsomaPose::ReturnPtr::ReturnPtr(const ReturnPtr& other)
  : ptr(other.ptr ? std::make_unique<ReturnState>(*other.ptr) : nullptr) {
  }

XsomaPose::ReturnPtr& XsomaPose::ReturnPtr::operator=(const ReturnPtr& other) {
  if(this == &other)
    return *this;
  if(!other.ptr) {
    ptr.reset();
    } else if(ptr) {
    *ptr = *other.ptr;
    } else {
    ptr = std::make_unique<ReturnState>(*other.ptr);
    }
  return *this;
  }

XsomaPose::ReturnPtr::ReturnPtr(ReturnPtr&&) noexcept = default;
XsomaPose::ReturnPtr& XsomaPose::ReturnPtr::operator=(ReturnPtr&&) noexcept = default;

void XsomaPose::ReturnPtr::reset() noexcept {
  ptr.reset();
  }

XsomaPose::ReturnState& XsomaPose::ReturnPtr::ensure() {
  if(!ptr)
    ptr = std::make_unique<ReturnState>();
  return *ptr;
  }

size_t XsomaPose::returnStateBytes() noexcept {
  return sizeof(ReturnState);
  }

const void* XsomaPose::returnPtr() const noexcept {
  return returnState.get();
  }

bool XsomaPose::hasReturnStateAllocated() const noexcept {
  return bool(returnState);
  }

XsomaPose::BoneSlab::~BoneSlab() {
  clear();
  }

XsomaPose::BoneSlab::BoneSlab(const BoneSlab& other) {
  if(other.boneCount == 0 && other.shadowCount == 0)
    return;
  allocate(other.boneCount, other.shadowCount);
  boneCount   = other.boneCount;
  shadowCount = other.shadowCount;
  if(boneCount > 0) {
    std::copy_n(other.tr,            boneCount, tr);
    std::copy_n(other.raw,           boneCount, raw);
    std::copy_n(other.base,          boneCount, base);
    std::copy_n(other.composedLocal, boneCount, composedLocal);
    std::copy_n(other.prevShown,     boneCount, prevShown);
    }
  if(shadowCount > 0)
    std::copy_n(other.shadowTr, shadowCount, shadowTr);
  }

XsomaPose::BoneSlab& XsomaPose::BoneSlab::operator=(const BoneSlab& other) {
  if(this == &other)
    return *this;
  if(other.boneCount == 0 && other.shadowCount == 0) {
    clear();
    return *this;
    }
  if(boneCapacity < other.boneCount || shadowCapacity < other.shadowCount)
    allocate(std::max(other.boneCount, boneCapacity), std::max(other.shadowCount, shadowCapacity));
  boneCount   = other.boneCount;
  shadowCount = other.shadowCount;
  if(boneCount > 0) {
    std::copy_n(other.tr,            boneCount, tr);
    std::copy_n(other.raw,           boneCount, raw);
    std::copy_n(other.base,          boneCount, base);
    std::copy_n(other.composedLocal, boneCount, composedLocal);
    std::copy_n(other.prevShown,     boneCount, prevShown);
    }
  if(shadowCount > 0)
    std::copy_n(other.shadowTr, shadowCount, shadowTr);
  return *this;
  }

XsomaPose::BoneSlab::BoneSlab(BoneSlab&& other) noexcept
  : boneCount(other.boneCount),
    shadowCount(other.shadowCount),
    boneCapacity(other.boneCapacity),
    shadowCapacity(other.shadowCapacity),
    bytes(other.bytes),
    storage(other.storage),
    tr(other.tr),
    shadowTr(other.shadowTr),
    raw(other.raw),
    base(other.base),
    composedLocal(other.composedLocal),
    prevShown(other.prevShown) {
  other.boneCount      = 0;
  other.shadowCount    = 0;
  other.boneCapacity   = 0;
  other.shadowCapacity = 0;
  other.bytes          = 0;
  other.storage        = nullptr;
  other.tr             = nullptr;
  other.shadowTr       = nullptr;
  other.raw            = nullptr;
  other.base           = nullptr;
  other.composedLocal  = nullptr;
  other.prevShown      = nullptr;
  }

XsomaPose::BoneSlab& XsomaPose::BoneSlab::operator=(BoneSlab&& other) noexcept {
  if(this == &other)
    return *this;
  clear();
  boneCount      = other.boneCount;
  shadowCount    = other.shadowCount;
  boneCapacity   = other.boneCapacity;
  shadowCapacity = other.shadowCapacity;
  bytes          = other.bytes;
  storage        = other.storage;
  tr             = other.tr;
  shadowTr       = other.shadowTr;
  raw            = other.raw;
  base           = other.base;
  composedLocal  = other.composedLocal;
  prevShown      = other.prevShown;
  other.boneCount      = 0;
  other.shadowCount    = 0;
  other.boneCapacity   = 0;
  other.shadowCapacity = 0;
  other.bytes          = 0;
  other.storage        = nullptr;
  other.tr             = nullptr;
  other.shadowTr       = nullptr;
  other.raw            = nullptr;
  other.base           = nullptr;
  other.composedLocal  = nullptr;
  other.prevShown      = nullptr;
  return *this;
  }

void XsomaPose::BoneSlab::allocate(size_t capBones, size_t capShadow) {
  clear();
  if(capBones == 0 && capShadow == 0)
    return;
  static_assert(std::is_trivially_copyable_v<Tempest::Matrix4x4>);
  static_assert(std::is_trivially_destructible_v<Tempest::Matrix4x4>);
  static_assert(std::is_trivially_copyable_v<asset::AnimationSample>);
  static_assert(std::is_trivially_destructible_v<asset::AnimationSample>);

  size_t cursor = 0;
  const size_t offTr = cursor;
  if(capBones > 0)
    cursor = alignUp(offTr + capBones * sizeof(Tempest::Matrix4x4), Align);

  const size_t offShadowTr = cursor;
  if(capShadow > 0)
    cursor = alignUp(offShadowTr + capShadow * sizeof(Tempest::Matrix4x4), Align);

  const size_t offRaw = alignUp(cursor, alignof(asset::AnimationSample));
  size_t offBase = 0, offComposedLocal = 0, offPrevShown = 0;
  if(capBones > 0) {
    offBase          = alignUp(offRaw           + capBones * sizeof(asset::AnimationSample), alignof(asset::AnimationSample));
    offComposedLocal = alignUp(offBase          + capBones * sizeof(asset::AnimationSample), alignof(asset::AnimationSample));
    offPrevShown     = alignUp(offComposedLocal + capBones * sizeof(asset::AnimationSample), alignof(asset::AnimationSample));
    cursor           = offPrevShown + capBones * sizeof(asset::AnimationSample);
    } else {
    cursor = offRaw;
    }

  const size_t total = alignUp(cursor, Align);
  void* mem     = ::operator new(total, std::align_val_t{Align});
  auto* bytePtr = static_cast<std::byte*>(mem);

  storage        = mem;
  boneCapacity   = capBones;
  shadowCapacity = capShadow;
  bytes          = total;

  if(capBones > 0) {
    tr            = reinterpret_cast<Tempest::Matrix4x4*>(bytePtr + offTr);
    raw           = reinterpret_cast<asset::AnimationSample*>(bytePtr + offRaw);
    base          = reinterpret_cast<asset::AnimationSample*>(bytePtr + offBase);
    composedLocal = reinterpret_cast<asset::AnimationSample*>(bytePtr + offComposedLocal);
    prevShown     = reinterpret_cast<asset::AnimationSample*>(bytePtr + offPrevShown);

    std::uninitialized_value_construct_n(tr,            capBones);
    std::uninitialized_value_construct_n(raw,           capBones);
    std::uninitialized_value_construct_n(base,          capBones);
    std::uninitialized_value_construct_n(composedLocal, capBones);
    std::uninitialized_value_construct_n(prevShown,     capBones);
    }

  if(capShadow > 0) {
    shadowTr = reinterpret_cast<Tempest::Matrix4x4*>(bytePtr + offShadowTr);
    std::uninitialized_value_construct_n(shadowTr, capShadow);
    }
  }

void XsomaPose::BoneSlab::clear() noexcept {
  if(storage != nullptr) {
    ::operator delete(storage, std::align_val_t{Align});
    storage        = nullptr;
    tr             = nullptr;
    shadowTr       = nullptr;
    raw            = nullptr;
    base           = nullptr;
    composedLocal  = nullptr;
    prevShown      = nullptr;
    boneCount      = 0;
    shadowCount    = 0;
    boneCapacity   = 0;
    shadowCapacity = 0;
    bytes          = 0;
    } else {
    boneCount   = 0;
    shadowCount = 0;
    }
  }

void XsomaPose::BoneSlab::reset(size_t newBones, size_t newShadow) {
  if(newBones == 0 && newShadow == 0) {
    clear();
    return;
    }
  if(newBones > boneCapacity || newShadow > shadowCapacity)
    allocate(std::max(newBones, boneCapacity), std::max(newShadow, shadowCapacity));
  boneCount   = newBones;
  shadowCount = newShadow;
  for(size_t i = 0; i < newBones; ++i) {
    tr[i].identity();
    raw[i]           = {};
    base[i]          = {};
    composedLocal[i] = {};
    prevShown[i]     = {};
    }
  for(size_t i = 0; i < newShadow; ++i)
    shadowTr[i].identity();
  }

XsomaPose::XsomaPose() = default;
XsomaPose::~XsomaPose() = default;
XsomaPose::XsomaPose(const XsomaPose&) = default;

XsomaPose& XsomaPose::operator=(const XsomaPose& other) {
  if(this == &other)
    return *this;
  rig                  = other.rig;
  skel                 = other.skel;
  srcSkel              = other.srcSkel;
  numBones             = other.numBones;
  shadowCount          = other.shadowCount;
  active               = other.active;
  returning            = other.returning;
  skeletonDirty        = other.skeletonDirty;
  preIkBuilt           = other.preIkBuilt;
  hasContacts          = other.hasContacts;
  hasShownFrame        = other.hasShownFrame;
  hasPrevShownFrame    = other.hasPrevShownFrame;
  hasPrevPostIkFrame   = other.hasPrevPostIkFrame;
  hasWeaponBody        = other.hasWeaponBody;
  activeClipDriven     = other.activeClipDriven;
  clipRootCancelActive = other.clipRootCancelActive;
  clipRootCancelXZ     = other.clipRootCancelXZ;
  clipRootCancelY      = other.clipRootCancelY;
  physicalDeltaActive  = other.physicalDeltaActive;
  pelvisClampActive    = other.pelvisClampActive;
  preIkHasClamp        = other.preIkHasClamp;
  rootBoneIdx          = other.rootBoneIdx;
  hipsBoneIdx          = other.hipsBoneIdx;
  clipMotionBoneIdx    = other.clipMotionBoneIdx;
  clipMotionOrigX      = other.clipMotionOrigX;
  clipMotionOrigY      = other.clipMotionOrigY;
  clipMotionOrigZ      = other.clipMotionOrigZ;
  pelvisClampMinY      = other.pelvisClampMinY;
  pelvisClampNomY      = other.pelvisClampNomY;
  pelvisClampDurMs     = other.pelvisClampDurMs;
  pelvisClampStart     = other.pelvisClampStart;
  pos                  = other.pos;
  preIkPos             = other.preIkPos;
  prevPostIkPos        = other.prevPostIkPos;
  floorY               = other.floorY;
  lastTick             = other.lastTick;
  preIkTick            = other.preIkTick;
  prevShownTick        = other.prevShownTick;
  prevPostIkTick       = other.prevPostIkTick;
  returnStartTick      = other.returnStartTick;
  returnDurationMs     = other.returnDurationMs;
  activeClipDriveGen   = other.activeClipDriveGen;
  activeClipOrigin     = other.activeClipOrigin;
  activeClipSeq        = other.activeClipSeq;
  rootCancelCache      = other.rootCancelCache;
  sharedData           = other.sharedData;
  if(other.numBones == 0)
    blend.reset();
  else
    blend = other.blend;
  overlayState         = other.overlayState;
  returnState          = other.returnState;
  bones                = other.bones;
  if(!other.hasPhysicalDeltaAllocated() || other.numBones == 0)
    std::vector<Tempest::Matrix4x4>{}.swap(physicalTr);
  else
    physicalTr = other.physicalTr;
  if(other.numBones == 0)
    std::vector<Tempest::Matrix4x4>{}.swap(prevPostIkTr);
  else if(other.prevPostIkTr.empty())
    prevPostIkTr.clear();
  else
    prevPostIkTr = other.prevPostIkTr;
  groundIk             = other.groundIk;
  reactionIk           = other.reactionIk;
  footContacts         = other.footContacts;
  return *this;
  }

XsomaPose::XsomaPose(XsomaPose&& other) noexcept
  : rig(other.rig),
    skel(other.skel),
    srcSkel(other.srcSkel),
    numBones(other.numBones),
    shadowCount(other.shadowCount),
    active(other.active),
    returning(other.returning),
    skeletonDirty(other.skeletonDirty),
    preIkBuilt(other.preIkBuilt),
    hasContacts(other.hasContacts),
    hasShownFrame(other.hasShownFrame),
    hasPrevShownFrame(other.hasPrevShownFrame),
    hasPrevPostIkFrame(other.hasPrevPostIkFrame),
    hasWeaponBody(other.hasWeaponBody),
    activeClipDriven(other.activeClipDriven),
    clipRootCancelActive(other.clipRootCancelActive),
    clipRootCancelXZ(other.clipRootCancelXZ),
    clipRootCancelY(other.clipRootCancelY),
    physicalDeltaActive(other.physicalDeltaActive),
    pelvisClampActive(other.pelvisClampActive),
    preIkHasClamp(other.preIkHasClamp),
    rootBoneIdx(other.rootBoneIdx),
    hipsBoneIdx(other.hipsBoneIdx),
    clipMotionBoneIdx(other.clipMotionBoneIdx),
    clipMotionOrigX(other.clipMotionOrigX),
    clipMotionOrigY(other.clipMotionOrigY),
    clipMotionOrigZ(other.clipMotionOrigZ),
    pelvisClampMinY(other.pelvisClampMinY),
    pelvisClampNomY(other.pelvisClampNomY),
    pelvisClampDurMs(other.pelvisClampDurMs),
    pelvisClampStart(other.pelvisClampStart),
    pos(other.pos),
    preIkPos(other.preIkPos),
    prevPostIkPos(other.prevPostIkPos),
    floorY(other.floorY),
    lastTick(other.lastTick),
    preIkTick(other.preIkTick),
    prevShownTick(other.prevShownTick),
    prevPostIkTick(other.prevPostIkTick),
    returnStartTick(other.returnStartTick),
    returnDurationMs(other.returnDurationMs),
    activeClipDriveGen(other.activeClipDriveGen),
    activeClipOrigin(other.activeClipOrigin),
    activeClipSeq(other.activeClipSeq),
    rootCancelCache(other.rootCancelCache),
    sharedData(std::move(other.sharedData)),
    blend(std::move(other.blend)),
    overlayState(std::move(other.overlayState)),
    returnState(std::move(other.returnState)),
    bones(std::move(other.bones)),
    physicalTr(std::move(other.physicalTr)),
    prevPostIkTr(std::move(other.prevPostIkTr)),
    groundIk(std::move(other.groundIk)),
    reactionIk(std::move(other.reactionIk)),
    footContacts(other.footContacts) {
  std::vector<Tempest::Matrix4x4>{}.swap(other.physicalTr);
  std::vector<Tempest::Matrix4x4>{}.swap(other.prevPostIkTr);
  other.rig                  = nullptr;
  other.skel                 = nullptr;
  other.srcSkel              = nullptr;
  other.numBones             = 0;
  other.shadowCount          = 0;
  other.active               = false;
  other.returning            = false;
  other.skeletonDirty        = false;
  other.preIkBuilt           = false;
  other.hasContacts          = false;
  other.hasShownFrame        = false;
  other.hasPrevShownFrame    = false;
  other.hasPrevPostIkFrame   = false;
  other.hasWeaponBody        = false;
  other.activeClipDriven     = false;
  other.clipRootCancelActive = false;
  other.clipRootCancelXZ     = false;
  other.clipRootCancelY      = false;
  other.physicalDeltaActive  = false;
  other.pelvisClampActive    = false;
  other.preIkHasClamp        = false;
  other.rootBoneIdx          = size_t(-1);
  other.hipsBoneIdx          = size_t(-1);
  other.clipMotionBoneIdx    = size_t(-1);
  other.clipMotionOrigX      = 0.f;
  other.clipMotionOrigY      = 0.f;
  other.clipMotionOrigZ      = 0.f;
  other.pelvisClampMinY      = 0.f;
  other.pelvisClampNomY      = 0.f;
  other.pelvisClampDurMs     = 0.f;
  other.pelvisClampStart     = 0;
  other.pos                  = Matrix4x4::mkIdentity();
  other.preIkPos             = Matrix4x4::mkIdentity();
  other.prevPostIkPos        = Matrix4x4::mkIdentity();
  other.floorY               = 0.f;
  other.lastTick             = 0;
  other.preIkTick            = 0;
  other.prevShownTick        = 0;
  other.prevPostIkTick       = 0;
  other.returnStartTick      = 0;
  other.returnDurationMs     = 180;
  other.activeClipDriveGen   = 1;
  other.activeClipOrigin     = 0;
  other.activeClipSeq        = nullptr;
  other.rootCancelCache      = {};
  other.footContacts         = {};
  }

XsomaPose& XsomaPose::operator=(XsomaPose&& other) noexcept {
  if(this == &other)
    return *this;
  rig                  = other.rig;
  skel                 = other.skel;
  srcSkel              = other.srcSkel;
  numBones             = other.numBones;
  shadowCount          = other.shadowCount;
  active               = other.active;
  returning            = other.returning;
  skeletonDirty        = other.skeletonDirty;
  preIkBuilt           = other.preIkBuilt;
  hasContacts          = other.hasContacts;
  hasShownFrame        = other.hasShownFrame;
  hasPrevShownFrame    = other.hasPrevShownFrame;
  hasPrevPostIkFrame   = other.hasPrevPostIkFrame;
  hasWeaponBody        = other.hasWeaponBody;
  activeClipDriven     = other.activeClipDriven;
  clipRootCancelActive = other.clipRootCancelActive;
  clipRootCancelXZ     = other.clipRootCancelXZ;
  clipRootCancelY      = other.clipRootCancelY;
  physicalDeltaActive  = other.physicalDeltaActive;
  pelvisClampActive    = other.pelvisClampActive;
  preIkHasClamp        = other.preIkHasClamp;
  rootBoneIdx          = other.rootBoneIdx;
  hipsBoneIdx          = other.hipsBoneIdx;
  clipMotionBoneIdx    = other.clipMotionBoneIdx;
  clipMotionOrigX      = other.clipMotionOrigX;
  clipMotionOrigY      = other.clipMotionOrigY;
  clipMotionOrigZ      = other.clipMotionOrigZ;
  pelvisClampMinY      = other.pelvisClampMinY;
  pelvisClampNomY      = other.pelvisClampNomY;
  pelvisClampDurMs     = other.pelvisClampDurMs;
  pelvisClampStart     = other.pelvisClampStart;
  pos                  = other.pos;
  preIkPos             = other.preIkPos;
  prevPostIkPos        = other.prevPostIkPos;
  floorY               = other.floorY;
  lastTick             = other.lastTick;
  preIkTick            = other.preIkTick;
  prevShownTick        = other.prevShownTick;
  prevPostIkTick       = other.prevPostIkTick;
  returnStartTick      = other.returnStartTick;
  returnDurationMs     = other.returnDurationMs;
  activeClipDriveGen   = other.activeClipDriveGen;
  activeClipOrigin     = other.activeClipOrigin;
  activeClipSeq        = other.activeClipSeq;
  rootCancelCache      = other.rootCancelCache;
  sharedData           = std::move(other.sharedData);
  blend                = std::move(other.blend);
  overlayState         = std::move(other.overlayState);
  returnState          = std::move(other.returnState);
  bones                = std::move(other.bones);
  physicalTr           = std::move(other.physicalTr);
  prevPostIkTr         = std::move(other.prevPostIkTr);
  groundIk             = std::move(other.groundIk);
  reactionIk           = std::move(other.reactionIk);
  footContacts         = other.footContacts;

  std::vector<Tempest::Matrix4x4>{}.swap(other.physicalTr);
  std::vector<Tempest::Matrix4x4>{}.swap(other.prevPostIkTr);
  other.rig                  = nullptr;
  other.skel                 = nullptr;
  other.srcSkel              = nullptr;
  other.numBones             = 0;
  other.shadowCount          = 0;
  other.active               = false;
  other.returning            = false;
  other.skeletonDirty        = false;
  other.preIkBuilt           = false;
  other.hasContacts          = false;
  other.hasShownFrame        = false;
  other.hasPrevShownFrame    = false;
  other.hasPrevPostIkFrame   = false;
  other.hasWeaponBody        = false;
  other.activeClipDriven     = false;
  other.clipRootCancelActive = false;
  other.clipRootCancelXZ     = false;
  other.clipRootCancelY      = false;
  other.physicalDeltaActive  = false;
  other.pelvisClampActive    = false;
  other.preIkHasClamp        = false;
  other.rootBoneIdx          = size_t(-1);
  other.hipsBoneIdx          = size_t(-1);
  other.clipMotionBoneIdx    = size_t(-1);
  other.clipMotionOrigX      = 0.f;
  other.clipMotionOrigY      = 0.f;
  other.clipMotionOrigZ      = 0.f;
  other.pelvisClampMinY      = 0.f;
  other.pelvisClampNomY      = 0.f;
  other.pelvisClampDurMs     = 0.f;
  other.pelvisClampStart     = 0;
  other.pos                  = Matrix4x4::mkIdentity();
  other.preIkPos             = Matrix4x4::mkIdentity();
  other.prevPostIkPos        = Matrix4x4::mkIdentity();
  other.floorY               = 0.f;
  other.lastTick             = 0;
  other.preIkTick            = 0;
  other.prevShownTick        = 0;
  other.prevPostIkTick       = 0;
  other.returnStartTick      = 0;
  other.returnDurationMs     = 180;
  other.activeClipDriveGen   = 1;
  other.activeClipOrigin     = 0;
  other.activeClipSeq        = nullptr;
  other.rootCancelCache      = {};
  other.footContacts         = {};
  return *this;
  }

AnimBlend& XsomaPose::ensureBlendPrepared() {
  auto& b = blend.ensure();
  if(!blend.prepared) {
    b.reset(numBones);
    b.setWeaponBody(hasWeaponBody);
    blend.prepared = true;
    }
  if(prevPostIkTr.size() != numBones)
    prevPostIkTr.resize(numBones);
  return b;
  }

XsomaPose::GroundIkState& XsomaPose::ensureGroundIk() {
  if(!groundIk) {
    auto& state = groundIk.ensure();
    state.ik.setSkeleton(skel);
    state.lean.setSkeleton(skel);
    if(state.ik.isValid() && !skeletonDirty && isBound() && hasShownFrame)
      state.ik.apply(bones.tr, numBones, floorY, Vec3{}, nullptr);
    return state;
    }
  return *groundIk;
  }

XsomaPose::ReactionIkState& XsomaPose::ensureReactionIk() {
  if(!reactionIk) {
    auto& state = reactionIk.ensure();
    state.gaze.setSkeleton(skel);
    state.flinch.setSkeleton(skel);
    state.reach.setSkeleton(skel);
    return state;
    }
  return *reactionIk;
  }

void XsomaPose::evalFk(const Skeleton& sk, size_t numBones,
                       const Tempest::Matrix4x4& worldPos,
                       const asset::AnimationSample* samples,
                       Tempest::Matrix4x4* outTr) {
  const bool affine = isAffineMat(worldPos);
  if(sk.ordered) {
    if(affine) {
      for(size_t i = 0; i < numBones; ++i) {
        const size_t parent = sk.nodes[i].parent;
        const Matrix4x4& pMat = (parent < numBones) ? outTr[parent] : worldPos;
        mulSampleDirect(outTr[i], pMat, samples[i]);
        }
      } else {
      for(size_t i = 0; i < numBones; ++i) {
        const size_t parent = sk.nodes[i].parent;
        const Matrix4x4& pMat = (parent < numBones) ? outTr[parent] : worldPos;
        mulSample(outTr[i], pMat, samples[i]);
        }
      }
    return;
    }

  bool done[XsomaPose::MaxBones] = {};
  auto solveBone = [&](auto&& self, size_t i) -> void {
    if(done[i])
      return;
    const size_t parent = sk.nodes[i].parent;
    if(parent < numBones)
      self(self, parent);
    const Matrix4x4& pMat = (parent < numBones) ? outTr[parent] : worldPos;
    if(affine)
      mulSampleDirect(outTr[i], pMat, samples[i]);
    else
      mulSample(outTr[i], pMat, samples[i]);
    done[i] = true;
    };
  for(size_t i = 0; i < numBones; ++i)
    solveBone(solveBone, i);
  }

void XsomaPose::bind(const RenderRig* renderRig, const Skeleton* sourceSkeleton) {
  rig         = renderRig;
  srcSkel     = sourceSkeleton;
  skel        = (rig != nullptr) ? &rig->skeleton() : nullptr;
  numBones    = (skel != nullptr) ? std::min(skel->nodes.size(), MaxBones) : 0;
  shadowCount = (srcSkel != nullptr) ? std::min(srcSkel->nodes.size(), MaxShadowBones) : 0;

  active               = false;
  returning            = false;
  skeletonDirty        = false;
  preIkBuilt           = false;
  hasContacts          = false;
  hasShownFrame        = false;
  hasPrevShownFrame    = false;
  hasPrevPostIkFrame   = false;
  hasWeaponBody        = false;
  activeClipDriven     = false;
  clipRootCancelActive = false;
  clipRootCancelXZ     = false;
  clipRootCancelY      = false;
  physicalDeltaActive  = false;
  pelvisClampActive    = false;
  preIkHasClamp        = false;
  rootBoneIdx          = size_t(-1);
  hipsBoneIdx          = size_t(-1);
  clipMotionBoneIdx    = size_t(-1);
  clipMotionOrigX      = 0.f;
  clipMotionOrigY      = 0.f;
  clipMotionOrigZ      = 0.f;
  rootCancelCache      = {};
  sharedData           = (skel != nullptr && numBones > 0) ? cachedSharedData(skel) : nullptr;
  if(sharedData != nullptr) {
    hipsBoneIdx   = sharedData->hipsBoneIdx;
    rootBoneIdx   = sharedData->rootBoneIdx;
    hasWeaponBody = (srcSkel != nullptr && srcSkel->findNode("ZS_RIGHTHAND") < srcSkel->nodes.size()) ||
                    sharedData->hasSkelWeaponBone;
    }
  bones.reset(numBones, shadowCount);
  overlayState.reset();
  groundIk.reset();
  reactionIk.reset();
  lastTick            = 0;
  preIkTick           = 0;
  prevShownTick       = 0;
  prevPostIkTick      = 0;
  returnStartTick     = 0;
  returnDurationMs    = 180;
  activeClipDriveGen  = 1;
  activeClipOrigin    = 0;
  activeClipSeq       = nullptr;
  footContacts        = {};
  pos                 = Matrix4x4::mkIdentity();
  preIkPos            = Matrix4x4::mkIdentity();
  prevPostIkPos       = Matrix4x4::mkIdentity();
  floorY              = 0.f;

  if(numBones == 0) {
    blend.reset();
    returnState.reset();
    std::vector<Matrix4x4>{}.swap(physicalTr);
    std::vector<Matrix4x4>{}.swap(prevPostIkTr);
    } else {
    if(blend) {
      blend->reset(0);
      blend->setWeaponBody(hasWeaponBody);
      }
    blend.prepared = false;
    if(returnState)
      returnState->blend.reset(0);
    physicalTr.clear();
    prevPostIkTr.clear();
    }

  if(skel != nullptr && numBones > 0 && sharedData != nullptr) {
    const auto* bindSamples = sharedData->bindSamples.data();
    std::copy_n(bindSamples, numBones, bones.raw);
    std::copy_n(bindSamples, numBones, bones.base);
    std::copy_n(bindSamples, numBones, bones.composedLocal);
    evalFk(*skel, numBones, pos, bones.composedLocal, bones.tr);
    }

  if(srcSkel != nullptr && shadowCount > 0) {
    for(size_t i = 0; i < shadowCount; ++i)
      bones.shadowTr[i] = Matrix4x4::mkIdentity();
    syncShadowBasePose();
    }
  }

void XsomaPose::decomposeWorldToLocal(const Skeleton& sk,
                                      const Matrix4x4& worldPos,
                                      const Matrix4x4* worldTr, size_t count,
                                      asset::AnimationSample* outSamples) {
  const size_t n = std::min(sk.nodes.size(), count);
  if(n == 0)
    return;

  std::array<Matrix4x4, MaxBones> invCache;
  std::array<uint8_t, MaxBones>   invComputed{};
  Matrix4x4 invWorldPos;
  bool      invWorldComputed = false;

  for(size_t i = 0; i < n; ++i) {
    const size_t     parent       = sk.nodes[i].parent;
    const Matrix4x4* invParentPtr = nullptr;
    Matrix4x4        invParentTmp;
    if(parent < n) {
      if(parent < MaxBones) {
        if(!invComputed[parent]) {
          invCache[parent] = worldTr[parent];
          invCache[parent].inverse();
          invComputed[parent] = 1;
          }
        invParentPtr = &invCache[parent];
        } else {
        invParentTmp = worldTr[parent];
        invParentTmp.inverse();
        invParentPtr = &invParentTmp;
        }
      } else {
      if(!invWorldComputed) {
        invWorldPos = worldPos;
        invWorldPos.inverse();
        invWorldComputed = true;
        }
      invParentPtr = &invWorldPos;
      }
    const Matrix4x4 local = (*invParentPtr) * worldTr[i];
    bool finite = true;
    const float* d = local.data();
    for(int k = 0; k < 16; ++k)
      finite &= std::isfinite(d[k]);
    outSamples[i] = finite ? sampleFromLocalMatrix(local) : sampleFromLocalMatrix(sk.nodes[i].tr);
    }
  }

void XsomaPose::setObjectMatrix(const Matrix4x4& worldPos, bool sync) {
  if(pos == worldPos)
    return;
  pos    = worldPos;
  floorY = worldPos.at(3, 1);
  if(sync && isActive()) {
    rebuildSkeleton(pos, floorY);
    syncShadowBasePose();
    } else if(isActive()) {
    skeletonDirty = true;
    preIkBuilt    = false;
    }
  }

void XsomaPose::beginFromWorldPalette(const Matrix4x4& worldPos,
                                      const Matrix4x4* prevPalette, size_t count,
                                      uint64_t tickCount) {
  if(!isBound())
    return;
  pos    = worldPos;
  floorY = worldPos.at(3, 1);
  const uint64_t now = std::max<uint64_t>(tickCount, 1);

  if(prevPalette != nullptr && count >= numBones) {
    decomposeWorldToLocal(*skel, worldPos, prevPalette, numBones, bones.base);
    } else if(!hasShownFrame) {
    std::copy_n(bindSamplesData(), numBones, bones.base);
    }

  std::copy_n(bones.base, numBones, bones.raw);
  std::copy_n(bones.base, numBones, bones.composedLocal);
  auto& b = blend.ensure();
  b.reset(numBones);
  b.setWeaponBody(hasWeaponBody);
  blend.prepared = true;
  if(prevPostIkTr.size() != numBones)
    prevPostIkTr.resize(numBones);
  b.transitionFrom(bones.base, numBones, now);
  if(returning && returnState)
    returnState->blend.reset(0);
  clearOverlays(true, now);

  active               = true;
  returning            = false;
  activeClipDriven     = false;
  activeClipOrigin     = 0;
  activeClipSeq        = nullptr;
  clipRootCancelActive = false;
  hasShownFrame        = true;
  hasPrevShownFrame    = false;
  hasPrevPostIkFrame   = false;
  lastTick             = now;
  prevShownTick        = 0;
  prevPostIkTick       = 0;
  physicalDeltaActive  = false;
  physicalTr.clear();
  skeletonDirty        = true;
  preIkBuilt           = false;
  rebuildSkeleton(pos, floorY);
  syncShadowBasePose();
  }

void XsomaPose::capturePrevFrame(uint64_t now) {
  if(hasShownFrame && lastTick < now) {
    std::copy_n(bones.base, numBones, bones.prevShown);
    prevShownTick     = lastTick;
    hasPrevShownFrame = true;
    if(isBound() && prevPostIkTr.size() >= numBones) {
      std::copy_n(bones.tr, numBones, prevPostIkTr.data());
      prevPostIkPos      = pos;
      prevPostIkTick     = lastTick;
      hasPrevPostIkFrame = true;
      }
    }
  }

void XsomaPose::beginReturnToLayer2B(uint64_t tickCount, bool immediate, uint64_t blendInMs, bool keepOverlays) {
  if(!active)
    return;
  if(!immediate && isBound() && hasShownFrame && skeletonDirty)
    rebuildSkeleton(pos, floorY);

  active               = false;
  activeClipDriven     = false;
  activeClipOrigin     = 0;
  activeClipSeq        = nullptr;
  clipRootCancelActive = false;
  physicalDeltaActive  = false;
  physicalTr.clear();
  if(blend && blend.prepared)
    blend->clearSteadySingleLayer();
  if(immediate || !keepOverlays)
    clearOverlays(true, tickCount);

  if(immediate || !isBound() || !hasShownFrame) {
    if(returning && returnState)
      returnState->blend.reset(0);
    returning = false;
    return;
    }

  const uint64_t now = std::max<uint64_t>(tickCount, 1);
  auto& rs = returnState.ensure();
  rs.raw.resize(numBones);
  rs.shown.resize(numBones);
  rs.prevPostIk.resize(numBones);
  decomposeWorldToLocal(*skel, pos, bones.tr, numBones, rs.shown.data());
  const asset::AnimationSample* prevPostIkPtr = nullptr;
  if(hasPrevPostIkFrame && prevPostIkTick < now && prevPostIkTr.size() >= numBones) {
    decomposeWorldToLocal(*skel, prevPostIkPos, prevPostIkTr.data(), numBones, rs.prevPostIk.data());
    prevPostIkPtr = rs.prevPostIk.data();
    }
  returnDurationMs = std::clamp<uint64_t>(blendInMs > 0 ? blendInMs : 180, 120, 300);
  rs.seq.blendIn   = returnDurationMs;
  rs.seq.blendOut  = 0;
  rs.blend.reset(numBones);
  rs.blend.transitionFrom(rs.shown.data(), numBones, now, prevPostIkPtr, prevPostIkTick);
  returning       = true;
  returnStartTick = now;
  }

void XsomaPose::evaluateMotionMatch(const MotionMatcher& matcher,
                                    const MotionMatcher::StepResult& step,
                                    uint64_t tickCount,
                                    const Matrix4x4& worldPos) {
  if(!isBound() || !matcher.isBound())
    return;

  const uint64_t now = std::max<uint64_t>(tickCount, 1);
  auto& b = ensureBlendPrepared();
  capturePrevFrame(now);
  const bool modeSwitched = activeClipDriven;

  pos                  = worldPos;
  floorY               = worldPos.at(3, 1);
  active               = true;
  if(returning && returnState)
    returnState->blend.reset(0);
  returning            = false;
  activeClipDriven     = false;
  activeClipOrigin     = 0;
  activeClipSeq        = nullptr;
  clipRootCancelActive = false;
  physicalDeltaActive  = false;
  physicalTr.clear();

  if(!hasShownFrame) {
    std::copy_n(bindSamplesData(), numBones, bones.base);
    b.transitionFrom(bones.base, numBones, now);
    } else if(step.switched || modeSwitched) {
    if(modeSwitched) {
      b.reset(numBones);
      b.setWeaponBody(hasWeaponBody);
      }
    b.transitionFrom(bones.base, numBones, now,
                     hasPrevShownFrame ? bones.prevShown : nullptr,
                     prevShownTick);
    }

  matcher.samplePose(bones.raw, numBones);

  if(step.switched && step.clipIndex >= 0 && matcher.bank() != nullptr) {
    const auto& bank = *matcher.bank();
    const auto& clip = bank.clip(size_t(step.clipIndex));
    if(clip.frameCount > 1) {
      const uint32_t f1 = std::min(step.frameIndex + 1, clip.frameCount - 1);
      if(f1 > step.frameIndex) {
        std::array<asset::AnimationSample, MaxBones> nextRaw{};
        bank.sampleFramePair(matcher.skeletonMap(), size_t(step.clipIndex), f1, f1, 0.f,
                             nextRaw.data(), numBones);
        b.setExternalTarget(bones.raw, nextRaw.data(), numBones, bank.fps());
        }
      }
    }

  b.apply(bones.raw, bones.base, numBones, now);
  lastTick      = now;
  hasShownFrame = true;
  footContacts  = step.footContacts;
  hasContacts   = step.valid;
  composeOverlays(now);
  skeletonDirty = true;
  preIkBuilt    = false;
  rebuildPreIk(pos);
  }

void XsomaPose::evaluateClipSamples(const asset::AnimationSample* samples, size_t count,
                                    bool switched, uint64_t tickCount,
                                    const Matrix4x4& worldPos,
                                    const MotionMatchBank::FootContacts& contacts) {
  if(!isBound() || samples == nullptr || count == 0)
    return;

  const uint64_t now = std::max<uint64_t>(tickCount, 1);
  auto& b = ensureBlendPrepared();
  capturePrevFrame(now);
  const bool modeSwitched = activeClipDriven;

  pos                  = worldPos;
  floorY               = worldPos.at(3, 1);
  active               = true;
  if(returning && returnState)
    returnState->blend.reset(0);
  returning            = false;
  activeClipDriven     = false;
  activeClipOrigin     = 0;
  activeClipSeq        = nullptr;
  clipRootCancelActive = false;
  physicalDeltaActive  = false;
  physicalTr.clear();

  const auto* bindSamples = bindSamplesData();
  if(!hasShownFrame) {
    std::copy_n(bindSamples, numBones, bones.base);
    b.transitionFrom(bones.base, numBones, now);
    } else if(switched || modeSwitched) {
    if(modeSwitched) {
      b.reset(numBones);
      b.setWeaponBody(hasWeaponBody);
      }
    b.transitionFrom(bones.base, numBones, now,
                     hasPrevShownFrame ? bones.prevShown : nullptr,
                     prevShownTick);
    }

  const size_t copyCount = std::min(count, numBones);
  for(size_t i = 0; i < copyCount; ++i)
    bones.raw[i] = samples[i];
  for(size_t i = copyCount; i < numBones; ++i)
    bones.raw[i] = bindSamples[i];

  b.apply(bones.raw, bones.base, numBones, now);
  lastTick      = now;
  hasShownFrame = true;
  footContacts  = contacts;
  hasContacts   = false;
  composeOverlays(now);
  skeletonDirty = true;
  preIkBuilt    = false;
  rebuildPreIk(pos);
  }

void XsomaPose::evaluateXsomaClip(const Animation::Sequence& seq,
                                  const Animation::XsomaClipData& clip,
                                  uint64_t localTimeMs,
                                  bool switched,
                                  uint64_t tickCount,
                                  const Matrix4x4& worldPos,
                                  uint64_t seqOrigin,
                                  const Animation::Sequence* haltSeq,
                                  float haltWeight,
                                  bool cancelVerticalRootMotion) {
  if(!isBound())
    return;
  const auto&  d         = clip.timing;
  const size_t idSize    = clip.xsomaNodeIndex.size();
  const size_t numFrames = d.numFrames;
  if(numFrames == 0 || idSize == 0 || clip.xsomaSamples.size() < numFrames * idSize)
    return;

  const uint64_t now = std::max<uint64_t>(tickCount, 1);
  auto& b = ensureBlendPrepared();
  capturePrevFrame(now);

  pos                 = worldPos;
  floorY              = worldPos.at(3, 1);
  active              = true;
  if(returning && returnState)
    returnState->blend.reset(0);
  returning           = false;
  physicalDeltaActive = false;
  physicalTr.clear();

  const auto* bindSamples = bindSamplesData();
  if(!hasShownFrame) {
    std::copy_n(bindSamples, numBones, bones.base);
    b.transitionFrom(bones.base, numBones, now);
    } else if(!activeClipDriven && !b.hasExternalSeed()) {
    b.transitionFrom(bones.base, numBones, now,
                     hasPrevShownFrame ? bones.prevShown : nullptr,
                     prevShownTick);
    }

  if(seqOrigin != 0) {
    if(switched && activeClipDriven && activeClipSeq == &seq && activeClipOrigin == seqOrigin)
      ++activeClipDriveGen;
    else if(!activeClipDriven || activeClipSeq != &seq || activeClipOrigin != seqOrigin)
      activeClipDriveGen = seqOrigin;
    activeClipOrigin = seqOrigin;
    } else {
    if(switched || !activeClipDriven || activeClipSeq != &seq)
      ++activeClipDriveGen;
    activeClipOrigin = activeClipDriveGen;
    }
  const uint64_t effectiveOrigin = activeClipDriveGen;
  activeClipSeq    = &seq;
  activeClipDriven = true;

  const bool  loop    = clip.loop;
  const float fpsRate = d.fpsRate > 0.f ? d.fpsRate : 60.f;
  const auto  k       = AnimSample::keys(localTimeMs, fpsRate, loop ? d.loopFrames() : numFrames, loop, seq.reverse);
  const bool  smooth  = d.sparse && AnimSample::enabled();

  const auto* sampleA = &clip.xsomaSamples[k.a * idSize];
  const auto* sampleB = &clip.xsomaSamples[k.b * idSize];
  const auto* before  = (smooth && k.hasBefore) ? &clip.xsomaSamples[k.before * idSize] : nullptr;
  const auto* after   = (smooth && k.hasAfter)  ? &clip.xsomaSamples[k.after  * idSize] : nullptr;
  const auto  w       = smooth ? AnimSample::Weights::make(k.t) : AnimSample::Weights{};

  std::copy_n(bindSamples, numBones, bones.raw);

  // Determine which bone carries root motion already consumed by worldPos/Pose so we can
  // strip that travel BEFORE driving blend. Otherwise blend retains the accumulated root
  // offset (-127 cm on T_1HJUMPB, 200 cm on strafes, etc.) and replays it as a backwards
  // teleport + forward slide when transitioning to a stationary clip (hasMoveTr == false).
  size_t      cancelBoneIdx = size_t(-1);
  asset::Vec3 cancelOrig{};
  const bool cancelXZ = d.hasMoveTr;
  const bool cancelY  = cancelVerticalRootMotion;
  if(cancelXZ || cancelY) {
    size_t rootCol   = size_t(-1);
    size_t hipsCol   = size_t(-1);
    bool   rootMoves = false;
    if(rootCancelCache.clip == &clip &&
       rootCancelCache.samplesData == clip.xsomaSamples.data() &&
       rootCancelCache.nodeIndexData == clip.xsomaNodeIndex.data() &&
       rootCancelCache.numFrames == numFrames &&
       rootCancelCache.idSize == idSize) {
      rootCol   = rootCancelCache.rootCol;
      hipsCol   = rootCancelCache.hipsCol;
      rootMoves = rootCancelCache.rootMoves;
      } else {
      for(size_t i = 0; i < idSize; ++i) {
        const size_t idx = clip.xsomaNodeIndex[i];
        if(idx == rootBoneIdx)
          rootCol = i;
        if(idx == hipsBoneIdx)
          hipsCol = i;
        }
      if(rootCol != size_t(-1) && rootBoneIdx < numBones) {
        const auto& p0 = clip.xsomaSamples[rootCol].position;
        for(size_t f = 1; f < numFrames; ++f) {
          const auto& pf = clip.xsomaSamples[f * idSize + rootCol].position;
          if(std::fabs(pf.x - p0.x) > 1e-4f || std::fabs(pf.y - p0.y) > 1e-4f || std::fabs(pf.z - p0.z) > 1e-4f) {
            rootMoves = true;
            break;
            }
          }
        }
      rootCancelCache.clip          = &clip;
      rootCancelCache.samplesData   = clip.xsomaSamples.data();
      rootCancelCache.nodeIndexData = clip.xsomaNodeIndex.data();
      rootCancelCache.numFrames     = numFrames;
      rootCancelCache.idSize        = idSize;
      rootCancelCache.rootCol       = rootCol;
      rootCancelCache.hipsCol       = hipsCol;
      rootCancelCache.rootMoves     = rootMoves;
      }
    if(rootMoves) {
      cancelBoneIdx = rootBoneIdx;
      cancelOrig    = bindSamples[rootBoneIdx].position;
      } else if(hipsCol != size_t(-1) && hipsBoneIdx < numBones) {
      cancelBoneIdx = hipsBoneIdx;
      cancelOrig    = clip.xsomaSamples[hipsCol].position;
      }
    }

  auto stripConsumedRoot = [&](asset::AnimationSample s) {
    if(cancelXZ) {
      s.position.x = cancelOrig.x;
      s.position.z = cancelOrig.z;
      }
    if(cancelY)
      s.position.y = cancelOrig.y;
    return s;
    };

  const bool steadySingle = !switched && b.isSteadySingleLayer(&seq, effectiveOrigin, now);
  const uint32_t* nodeIndex = clip.xsomaNodeIndex.data();

  if(steadySingle) {
    if(smooth) {
      auto sampleSmoothLoop = [&](auto fn) {
        for(size_t i = 0; i < idSize; ++i) {
          const size_t idx = nodeIndex[i];
          if(idx >= numBones)
            continue;
          if(idx == cancelBoneIdx) {
            const asset::AnimationSample sA = stripConsumedRoot(sampleA[i]);
            const asset::AnimationSample sB = stripConsumedRoot(sampleB[i]);
            asset::AnimationSample sBefore{}, sAfter{};
            const asset::AnimationSample* pBefore = nullptr;
            const asset::AnimationSample* pAfter  = nullptr;
            if(before != nullptr) {
              sBefore = stripConsumedRoot(before[i]);
              pBefore = &sBefore;
              }
            if(after != nullptr) {
              sAfter = stripConsumedRoot(after[i]);
              pAfter = &sAfter;
              }
            bones.raw[idx] = fn(pBefore, sA, sB, pAfter);
            } else {
            bones.raw[idx] = fn(before != nullptr ? (before + i) : nullptr,
                                sampleA[i], sampleB[i],
                                after != nullptr ? (after + i) : nullptr);
            }
          }
        };
      if(w.isZero) {
        sampleSmoothLoop([&](const asset::AnimationSample* pBefore,
                             const asset::AnimationSample& sA,
                             const asset::AnimationSample& sB,
                             const asset::AnimationSample* pAfter) {
          return AnimSample::mixWeighted(pBefore, sA, sB, pAfter, w);
          });
        } else if(before != nullptr && after != nullptr) {
        sampleSmoothLoop([&](const asset::AnimationSample* pBefore,
                             const asset::AnimationSample& sA,
                             const asset::AnimationSample& sB,
                             const asset::AnimationSample* pAfter) {
          return AnimSample::mixWeightedNonZero<true, true>(pBefore, sA, sB, pAfter, w);
          });
        } else if(before != nullptr) {
        sampleSmoothLoop([&](const asset::AnimationSample* pBefore,
                             const asset::AnimationSample& sA,
                             const asset::AnimationSample& sB,
                             const asset::AnimationSample* pAfter) {
          return AnimSample::mixWeightedNonZero<true, false>(pBefore, sA, sB, pAfter, w);
          });
        } else if(after != nullptr) {
        sampleSmoothLoop([&](const asset::AnimationSample* pBefore,
                             const asset::AnimationSample& sA,
                             const asset::AnimationSample& sB,
                             const asset::AnimationSample* pAfter) {
          return AnimSample::mixWeightedNonZero<false, true>(pBefore, sA, sB, pAfter, w);
          });
        } else {
        sampleSmoothLoop([&](const asset::AnimationSample* pBefore,
                             const asset::AnimationSample& sA,
                             const asset::AnimationSample& sB,
                             const asset::AnimationSample* pAfter) {
          return AnimSample::mixWeightedNonZero<false, false>(pBefore, sA, sB, pAfter, w);
          });
        }
      } else if(k.t == 0.f) {
      for(size_t i = 0; i < idSize; ++i) {
        const size_t idx = nodeIndex[i];
        if(idx >= numBones)
          continue;
        bones.raw[idx] = (idx == cancelBoneIdx) ? stripConsumedRoot(sampleA[i]) : sampleA[i];
        }
      } else {
      for(size_t i = 0; i < idSize; ++i) {
        const size_t idx = nodeIndex[i];
        if(idx >= numBones)
          continue;
        if(idx == cancelBoneIdx) {
          const asset::AnimationSample sA = stripConsumedRoot(sampleA[i]);
          const asset::AnimationSample sB = stripConsumedRoot(sampleB[i]);
          bones.raw[idx] = mix(sA, sB, k.t);
          } else {
          bones.raw[idx] = mix(sampleA[i], sampleB[i], k.t);
          }
        }
      }
    } else {
    // Keep stripped root samples alive through blend.apply(): AnimBlend::drive() stores pointers.
    std::array<uint8_t, MaxBones> keyed{};
    asset::AnimationSample strippedA{}, strippedB{}, strippedBefore{}, strippedAfter{};

    for(size_t i = 0; i < idSize; ++i) {
      const size_t idx = nodeIndex[i];
      if(idx >= numBones)
        continue;
      keyed[idx] = 1;
      const asset::AnimationSample* pA = &sampleA[i];
      const asset::AnimationSample* pB = &sampleB[i];
      const asset::AnimationSample* pBefore = (before != nullptr) ? (before + i) : nullptr;
      const asset::AnimationSample* pAfter  = (after  != nullptr) ? (after  + i) : nullptr;
      if(idx == cancelBoneIdx) {
        strippedA = stripConsumedRoot(sampleA[i]);
        strippedB = stripConsumedRoot(sampleB[i]);
        pA = &strippedA;
        pB = &strippedB;
        if(before != nullptr) {
          strippedBefore = stripConsumedRoot(before[i]);
          pBefore = &strippedBefore;
          }
        if(after != nullptr) {
          strippedAfter = stripConsumedRoot(after[i]);
          pAfter = &strippedAfter;
          }
        }
      if(smooth) {
        bones.raw[idx] = AnimSample::mixWeighted(pBefore, *pA, *pB, pAfter, w);
        } else {
        bones.raw[idx] = mix(*pA, *pB, k.t);
        }
      b.drive(idx, seq, effectiveOrigin, *pA, *pB, fpsRate,
              pBefore, pAfter,
              k.t, smooth, clip.blendInMs, clip.blendOutMs);
      }

    for(size_t bi = 0; bi < numBones; ++bi) {
      if(!keyed[bi])
        b.drive(bi, seq, effectiveOrigin, bindSamples[bi], bindSamples[bi], fpsRate,
                nullptr, nullptr, 0.f, false, clip.blendInMs, clip.blendOutMs);
      }
    }

  const bool blending = b.apply(bones.raw, bones.base, numBones, now);
  if(!blending)
    b.markSteadySingleLayer(&seq, effectiveOrigin, now);

  if(haltSeq != nullptr && haltSeq->xsoma != nullptr && haltWeight > 0.f) {
    const auto&  hc     = *haltSeq->xsoma;
    const auto&  hd     = hc.timing;
    const size_t hIdSz  = hc.xsomaNodeIndex.size();
    const size_t hFrms  = hd.numFrames;
    if(hFrms > 0 && hIdSz > 0 && hc.xsomaSamples.size() >= hFrms * hIdSz) {
      const bool  hLoop = hc.loop;
      const float hFps  = hd.fpsRate > 0.f ? hd.fpsRate : 60.f;
      const auto  hk    = AnimSample::keys(now, hFps, hLoop ? hd.loopFrames() : hFrms, hLoop, false);
      const auto* ha    = &hc.xsomaSamples[hk.a * hIdSz];
      const auto* hb    = &hc.xsomaSamples[hk.b * hIdSz];
      const float hw    = quinticEase(haltWeight);
      for(size_t i = 0; i < hIdSz; ++i) {
        const size_t idx = hc.xsomaNodeIndex[i];
        if(idx >= numBones)
          continue;
        bones.base[idx] = mix(bones.base[idx], mix(ha[i], hb[i], hk.t), hw);
        }
      }
    }

  // Root motion was already stripped prior to blend.drive/blend.apply above.
  clipRootCancelActive = false;
  clipRootCancelXZ     = false;
  clipRootCancelY      = false;
  clipMotionBoneIdx    = size_t(-1);

  lastTick      = now;
  hasShownFrame = true;
  footContacts  = {};
  hasContacts   = false;
  composeOverlays(now);
  skeletonDirty = true;
  preIkBuilt    = false;
  rebuildPreIk(pos);
  }

void XsomaPose::importWorldPalette(const Matrix4x4& worldPos,
                                   const Matrix4x4* rigPalette, size_t count,
                                   uint64_t tickCount) {
  if(!isBound() || rigPalette == nullptr || count < numBones)
    return;

  const uint64_t now = std::max<uint64_t>(tickCount, 1);
  if(tickCount > 0)
    capturePrevFrame(now);

  pos                  = worldPos;
  floorY               = worldPos.at(3, 1);
  activeClipDriven     = false;
  activeClipOrigin     = 0;
  activeClipSeq        = nullptr;
  clipRootCancelActive = false;
  physicalDeltaActive  = false;
  physicalTr.clear();
  if(blend && blend.prepared)
    blend->clearSteadySingleLayer();

  decomposeWorldToLocal(*skel, worldPos, rigPalette, numBones, bones.base);
  std::copy_n(bones.base, numBones, bones.raw);
  if(tickCount > 0)
    lastTick = now;
  hasShownFrame = true;
  composeOverlays(now);
  evalFk(*skel, numBones, pos, bones.composedLocal, bones.tr);
  skeletonDirty = false;
  preIkPos      = pos;
  preIkTick     = lastTick;
  preIkHasClamp = false;
  preIkBuilt    = !((groundIk && groundIk->lean.hasOffset()) || pelvisClampActive || clipRootCancelActive);
  }

const FootIk& XsomaPose::footIk() const {
  if(groundIk)
    return groundIk->ik;
  static const FootIk emptyFootIk{};
  return emptyFootIk;
  }

bool XsomaPose::isFootIkValid() const {
  return groundIk ? groundIk->ik.isValid() : FootIk::isValidFor(skel);
  }

bool XsomaPose::isFootIkQuadruped() const {
  return groundIk ? groundIk->ik.isQuadruped() : FootIk::isQuadrupedFor(skel);
  }

void XsomaPose::probeFootIk(FootIk::Probe& p, const FootIk::Input& in) const {
  if(groundIk)
    groundIk->ik.probe(p, in);
  else
    FootIk::probeDefault(skel, p, in);
  }

void XsomaPose::debugLogFootIk(std::string_view name, const FootIk::Input& in, bool verbose) {
  if(groundIk)
    groundIk->ik.debugLog(name, in, verbose);
  else if(FootIk::isDebugLogging() && isFootIkValid())
    ensureGroundIk().ik.debugLog(name, in, verbose);
  }

const FootIk& XsomaPose::ensureFootIk() {
  return ensureGroundIk().ik;
  }

const Lean& XsomaPose::leanIk() const {
  if(groundIk)
    return groundIk->lean;
  static const Lean emptyLean{};
  return emptyLean;
  }

bool XsomaPose::isLeanValid() const {
  return groundIk ? groundIk->lean.isValid() : Lean::isValidFor(skel);
  }

void XsomaPose::probeLean(Lean::Probe& p) const {
  if(groundIk)
    groundIk->lean.probe(p);
  else
    Lean::probeDefault(skel, p);
  }

const Reach& XsomaPose::reachIk() const {
  if(reactionIk)
    return reactionIk->reach;
  static const Reach emptyReach{};
  return emptyReach;
  }

bool XsomaPose::isReachValid() const {
  return reactionIk ? reactionIk->reach.isValid() : Reach::isValidFor(skel);
  }

Reach::RigMetrics XsomaPose::reachMetrics() const {
  if(reactionIk) {
    Reach::RigMetrics m;
    const auto& rc = reactionIk->reach;
    m.armLength = rc.armLength();
    m.upper[0]  = rc.upperBone(0);
    m.upper[1]  = rc.upperBone(1);
    m.foot[0]   = rc.footBone(0);
    m.foot[1]   = rc.footBone(1);
    return m;
    }
  return Reach::rigMetricsFor(skel);
  }

void XsomaPose::probeReach(Reach::Probe& p) const {
  if(reactionIk)
    reactionIk->reach.probe(p);
  else
    Reach::probeDefault(skel, p);
  }

const Gaze& XsomaPose::gazeIk() const {
  if(reactionIk)
    return reactionIk->gaze;
  static const Gaze emptyGaze{};
  return emptyGaze;
  }

bool XsomaPose::isGazeValid() const {
  return reactionIk ? reactionIk->gaze.isValid() : Gaze::isValidFor(skel);
  }

void XsomaPose::clearGaze() {
  if(reactionIk)
    reactionIk->gaze.clear();
  }

void XsomaPose::probeGaze(Gaze::Probe& p) const {
  if(reactionIk)
    reactionIk->gaze.probe(p);
  else
    Gaze::probeDefault(skel, nullptr, 0, Vec3{}, p);
  }

void XsomaPose::probeGaze(Gaze::Probe& p, const Vec3& forward) const {
  if(reactionIk)
    reactionIk->gaze.probe(p);
  else {
    const Matrix4x4* tr = isBound() ? bones.tr : nullptr;
    Gaze::probeDefault(skel, tr, isBound() ? numBones : 0, forward, p);
    }
  }

const Flinch& XsomaPose::flinchIk() const {
  if(reactionIk)
    return reactionIk->flinch;
  static const Flinch emptyFlinch{};
  return emptyFlinch;
  }

bool XsomaPose::isFlinchValid() const {
  return reactionIk ? reactionIk->flinch.isValid() : Flinch::isValidFor(skel);
  }

void XsomaPose::flinchHit(const Flinch::Hit& hit, const Vec3& forward) {
  if(!isBound())
    return;
  if(!reactionIk && (!Flinch::isEnabled() || !isFlinchValid()))
    return;
  ensureReactionIk().flinch.hit(hit, forward);
  }

void XsomaPose::flinchBump(const Flinch::Bump& hit, const Vec3& forward) {
  if(!isBound())
    return;
  if(!reactionIk) {
    const Vec3 n = IkMath::normalize(Vec3(hit.normal.x, 0.f, hit.normal.z));
    if(hit.kind >= Flinch::Bump::KindCount || !(IkMath::length(n) >= 0.5f) ||
       !(hit.strength > 0.f) || !isFlinchValid())
      return;
    }
  ensureReactionIk().flinch.bump(hit, forward);
  }

void XsomaPose::probeFlinch(Flinch::Probe& p) const {
  if(reactionIk)
    reactionIk->flinch.probe(p);
  else
    Flinch::probeDefault(skel, p);
  }

bool XsomaPose::updateLean(const Lean::Input& in) {
  if(!isBound())
    return false;
  if(!groundIk) {
    const float dt    = float(in.dt) / 1000.f;
    const Vec3  f     = IkMath::normalize(Vec3(in.forward.x, 0.f, in.forward.z));
    const bool  track = (in.active || in.grounded) && Lean::isEnabled() && dt > 0.f && IkMath::length(f) > 0.5f;
    if(!track || !isLeanValid())
      return false;
    } else if(!groundIk->lean.isValid()) {
    return false;
    }
  const bool changed = ensureGroundIk().lean.update(in);
  if(changed) {
    skeletonDirty = true;
    preIkBuilt    = false;
    }
  return changed;
  }

void XsomaPose::prepareFootIkCapture() {
  if(!isBound() || !isFootIkValid())
    return;
  if(!preIkBuilt)
    rebuildPreIk(pos);
  ensureGroundIk().ik.capture(bones.tr, numBones);
  }

bool XsomaPose::updateFootIk(FootIk::Input in, bool useContactHints) {
  if(!isBound())
    return false;
  if(!groundIk) {
    if(!in.enable || in.hardOff || in.dt == 0 || !isFootIkValid())
      return false;
    bool anyGround = false;
    for(const auto& g : in.ground)
      anyGround |= g.hasCol;
    if(!anyGround)
      return false;
    } else if(!groundIk->ik.isValid()) {
    return false;
    }
  if(useContactHints && hasContacts) {
    in.ground[0].contactHint = std::max(footContacts.leftHeel, footContacts.leftToe);
    in.ground[1].contactHint = std::max(footContacts.rightHeel, footContacts.rightToe);
    }
  const bool changed = ensureGroundIk().ik.update(in);
  if(changed)
    skeletonDirty = true;
  return changed;
  }

bool XsomaPose::updateGaze(const Gaze::Input& in) {
  if(!isBound())
    return false;
  if(!reactionIk) {
    const bool mayActivate =
      (Gaze::isEnabled() && (in.active || in.steady)) ||
      (in.talk.x != 0.f || in.talk.y != 0.f || in.talk.z != 0.f);
    if(!mayActivate || !isGazeValid())
      return false;
    } else if(!reactionIk->gaze.isValid()) {
    return false;
    }
  if(skeletonDirty)
    rebuildSkeleton(pos, floorY);
  auto& gaze = ensureReactionIk().gaze;
  if(gaze.isIdle()) // apply() is skipped then, and it is what remembers where the head is
    gaze.syncFromSkeleton(bones.tr, numBones);
  const bool changed = gaze.update(in);
  if(changed)
    skeletonDirty = true;
  return changed;
  }

bool XsomaPose::updateFlinch(const Flinch::Input& in) {
  if(!isBound() || !reactionIk || !reactionIk->flinch.isValid())
    return false;
  const bool changed = reactionIk->flinch.update(in);
  if(changed)
    skeletonDirty = true;
  return changed;
  }

bool XsomaPose::updateReach(const Reach::Input& in) {
  if(!isBound())
    return false;
  if(!reactionIk) {
    const bool mayActivate =
      in.active ||
      (in.v2 && !in.external && in.stopping) ||
      (in.v2 && in.combatStance != Reach::CombatStance::None && !in.combatBusy && in.combatWall > 0.f);
    if(!mayActivate || !isReachValid())
      return false;
    } else if(!reactionIk->reach.isValid()) {
    return false;
    }
  if(skeletonDirty)
    rebuildSkeleton(pos, floorY);
  const bool changed = ensureReactionIk().reach.update(in);
  if(changed)
    skeletonDirty = true;
  return changed;
  }

void XsomaPose::flushSkeleton() {
  if(!isBound())
    return;
  if(skeletonDirty)
    rebuildSkeleton(pos, floorY);
  syncShadowBasePose();
  }

void XsomaPose::setPelvisFloorClamp(float minHipsWorldYCm, float nominalHipsWorldYCm,
                                    float durationSec, uint64_t startTick) {
  if(!std::isfinite(minHipsWorldYCm) || !std::isfinite(nominalHipsWorldYCm) || !(durationSec > 0.f)) {
    clearPelvisFloorClamp();
    return;
    }
  pelvisClampMinY   = minHipsWorldYCm;
  pelvisClampNomY   = std::max(minHipsWorldYCm, nominalHipsWorldYCm);
  pelvisClampDurMs  = durationSec * 1000.f;
  pelvisClampStart  = std::max<uint64_t>(startTick, 1);
  pelvisClampActive = true;
  skeletonDirty     = true;
  preIkBuilt        = false;
  }

void XsomaPose::clearPelvisFloorClamp() {
  if(pelvisClampActive || preIkHasClamp) {
    pelvisClampActive = false;
    preIkHasClamp     = false;
    preIkBuilt        = false;
    skeletonDirty     = true;
    } else {
    pelvisClampActive = false;
    }
  }

void XsomaPose::rebuildPreIk(const Matrix4x4& worldPos) {
  if(!isBound())
    return;
  Matrix4x4 fkWorld = worldPos;
  if(clipRootCancelActive && clipMotionBoneIdx < numBones) {
    const float cx = clipRootCancelXZ ? (bones.composedLocal[clipMotionBoneIdx].position.x - clipMotionOrigX) : 0.f;
    const float cy = clipRootCancelY  ? (bones.composedLocal[clipMotionBoneIdx].position.y - clipMotionOrigY) : 0.f;
    const float cz = clipRootCancelXZ ? (bones.composedLocal[clipMotionBoneIdx].position.z - clipMotionOrigZ) : 0.f;
    if(std::isfinite(cx) && std::isfinite(cy) && std::isfinite(cz) &&
       (std::abs(cx) > 1e-5f || std::abs(cy) > 1e-5f || std::abs(cz) > 1e-5f))
      fkWorld.translate(Vec3(-cx, -cy, -cz));
    }
  evalFk(*skel, numBones, fkWorld, bones.composedLocal, bones.tr);
  if(pelvisClampActive && hipsBoneIdx < numBones) {
    const float elapsedMs = (lastTick >= pelvisClampStart) ? float(lastTick - pelvisClampStart) : 0.f;
    if(elapsedMs >= pelvisClampDurMs) {
      pelvisClampActive = false;
      } else {
      const float u = std::clamp(elapsedMs / std::max(pelvisClampDurMs, 1.f), 0.f, 1.f);
      const float minY = pelvisClampMinY + (pelvisClampNomY - pelvisClampMinY) * u;
      const float curY = bones.tr[hipsBoneIdx].at(3, 1);
      if(std::isfinite(curY) && curY < minY) {
        const float lift = minY - curY;
        for(size_t i = 0; i < numBones; ++i)
          bones.tr[i].set(3, 1, bones.tr[i].at(3, 1) + lift);
        }
      }
    }
  if(groundIk && groundIk->lean.hasOffset())
    groundIk->lean.apply(bones.tr, numBones, Vec3(worldPos.at(3, 0), worldPos.at(3, 1), worldPos.at(3, 2)));
  preIkBuilt    = true;
  preIkPos      = worldPos;
  preIkTick     = lastTick;
  preIkHasClamp = pelvisClampActive;
  }

void XsomaPose::rebuildSkeleton(const Matrix4x4& worldPos, float ikFloorY) {
  if(!isBound())
    return;
  if(!preIkBuilt || preIkPos != worldPos || (pelvisClampActive && preIkTick != lastTick))
    rebuildPreIk(worldPos);
  const bool ikActive      = groundIk && groundIk->ik.isValid();
  const bool gazeActive    = reactionIk && !reactionIk->gaze.isIdle();
  const bool flinchActive  = reactionIk && reactionIk->flinch.isActive();
  const bool reachActive   = reactionIk && reactionIk->reach.needsApply();
  const bool postIkMutates = ikActive || gazeActive || flinchActive || reachActive;
  if(ikActive)
    groundIk->ik.apply(bones.tr, numBones, ikFloorY, Vec3{}, nullptr);
  if(gazeActive)
    reactionIk->gaze.apply(bones.tr, numBones);
  if(flinchActive)
    reactionIk->flinch.apply(bones.tr, numBones);
  if(reachActive)
    reactionIk->reach.apply(bones.tr, numBones);
  if(postIkMutates)
    preIkBuilt = false;
  skeletonDirty = false;
  }

const Matrix4x4& XsomaPose::bone(size_t i) const {
  static const Matrix4x4 kIdent = Matrix4x4::mkIdentity();
  if(!isBound() || i >= numBones)
    return kIdent;
  return bones.tr[i];
  }

const Matrix4x4& XsomaPose::shadowBone(size_t i) const {
  static const Matrix4x4 kIdent = Matrix4x4::mkIdentity();
  if(srcSkel == nullptr || i >= shadowCount || bones.shadowTr == nullptr)
    return kIdent;
  return bones.shadowTr[i];
  }

bool XsomaPose::syncShadowBasePose() {
  if(!isBound() || srcSkel == nullptr || shadowCount == 0 || bones.shadowTr == nullptr)
    return false;
  return rig->syncSourceFromRig(pos, bones.tr, numBones, *srcSkel, bones.shadowTr, shadowCount);
  }

bool XsomaPose::applyPhysicalDelta(const Matrix4x4* srcAfter, size_t srcCount) {
  if((!isActive() && !hasActiveOverlays()) || !isBound() || srcSkel == nullptr || shadowCount == 0 ||
     bones.shadowTr == nullptr || srcAfter == nullptr || srcCount < shadowCount) {
    physicalDeltaActive = false;
    physicalTr.clear();
    return false;
    }
  if(isActive() && skeletonDirty)
    rebuildSkeleton(pos, floorY);
  if(!syncShadowBasePose()) {
    physicalDeltaActive = false;
    physicalTr.clear();
    return false;
    }
  physicalTr.resize(numBones);
  std::copy_n(bones.tr, numBones, physicalTr.data());
  physicalDeltaActive = rig->transferSourceDeltaToRig(bones.shadowTr, srcAfter, shadowCount,
                                                      physicalTr.data(), numBones);
  if(!physicalDeltaActive)
    physicalTr.clear();
  return physicalDeltaActive;
  }

void XsomaPose::clearPhysicalDelta() {
  physicalDeltaActive = false;
  physicalTr.clear();
  }

bool XsomaPose::fillRenderPalette(Matrix4x4* rigPalette, size_t count,
                                  const RenderRig::Hands& hands) const {
  if(!isBound() || rigPalette == nullptr || count < numBones)
    return false;
  const Matrix4x4* src = (physicalDeltaActive && physicalTr.size() >= numBones) ? physicalTr.data() : bones.tr;
  std::copy_n(src, numBones, rigPalette);
  rig->applyOpenHandsOnly(rigPalette, count, hands.openLeft, hands.openRight);
  rig->applyTwistsOnly(rigPalette, count);
  return true;
  }

bool XsomaPose::blendReturnPalette(const Matrix4x4& worldPos,
                                     Matrix4x4* rigPalette, size_t count,
                                     uint64_t tickCount) {
  if(!returning || !isBound() || !returnState || rigPalette == nullptr || count < numBones)
    return false;
  auto& rs = *returnState;
  const uint64_t now = std::max<uint64_t>(tickCount, 1);
  if(now >= returnStartTick + returnDurationMs) {
    returning = false;
    rs.blend.reset(0);
    return false;
    }

  decomposeWorldToLocal(*skel, worldPos, rigPalette, numBones, rs.raw.data());
  for(size_t b = 0; b < numBones; ++b)
    rs.blend.drive(b, rs.seq, returnStartTick, rs.raw[b], rs.raw[b], 60.f);
  const bool stillBlending = rs.blend.apply(rs.raw.data(), rs.shown.data(), numBones, now);
  evalFk(*skel, numBones, worldPos, rs.shown.data(), rigPalette);
  rig->applyTwistsOnly(rigPalette, count);
  if(!stillBlending) {
    returning = false;
    rs.blend.reset(0);
    }
  return true;
  }

bool XsomaPose::sampleShadowPose(const RenderRig& rig,
                                 const Skeleton& xsomaSkel,
                                 const Skeleton& shadowSkel,
                                 const Animation::XsomaClipData& clip,
                                 float at, bool cancelRootMotion,
                                 Matrix4x4* outShadowTr, size_t outCount) {
  const size_t rigCount = std::min(xsomaSkel.nodes.size(), MaxBones);
  const size_t srcCount = std::min(shadowSkel.nodes.size(), MaxShadowBones);
  if(rigCount == 0 || srcCount == 0 || rig.bones() > rigCount || outShadowTr == nullptr || outCount < srcCount)
    return false;

  const auto&  d      = clip.timing;
  const size_t idSize = clip.xsomaNodeIndex.size();
  if(d.numFrames == 0 || idSize == 0 || clip.xsomaSamples.size() < size_t(d.numFrames) * idSize)
    return false;

  std::array<asset::AnimationSample, MaxBones> localSamples{};
  if(const auto shared = cachedSharedData(&xsomaSkel); shared != nullptr && shared->numBones >= rigCount) {
    std::copy_n(shared->bindSamples.data(), rigCount, localSamples.data());
    } else {
    for(size_t b = 0; b < rigCount; ++b)
      localSamples[b] = sampleFromLocalMatrix(xsomaSkel.nodes[b].tr);
    }

  const float  f  = std::clamp(at, 0.f, 1.f) * float(d.numFrames - 1);
  const size_t fa = std::min(size_t(f), size_t(d.numFrames - 1));
  const size_t fb = std::min(fa + 1, size_t(d.numFrames - 1));
  const float  a  = f - float(fa);
  for(size_t c = 0; c < idSize; ++c) {
    const size_t idx = clip.xsomaNodeIndex[c];
    if(idx < rigCount)
      localSamples[idx] = mix(clip.xsomaSamples[fa * idSize + c], clip.xsomaSamples[fb * idSize + c], a);
    }

  Matrix4x4 fkWorld = Matrix4x4::mkIdentity();
  if(cancelRootMotion) {
    size_t rootIdx = xsomaSkel.findRole(BoneRole::Root);
    if(rootIdx >= rigCount)
      rootIdx = xsomaSkel.findNode("Root");
    if(rootIdx >= rigCount && !xsomaSkel.rootNodes.empty())
      rootIdx = xsomaSkel.rootNodes[0];
    size_t hipsIdx = xsomaSkel.findNode("Hips");
    if(hipsIdx >= rigCount)
      hipsIdx = xsomaSkel.findRole(BoneRole::Pelvis);

    size_t rootCol = size_t(-1);
    size_t hipsCol = size_t(-1);
    for(size_t c = 0; c < idSize; ++c) {
      if(clip.xsomaNodeIndex[c] == rootIdx)
        rootCol = c;
      if(clip.xsomaNodeIndex[c] == hipsIdx)
        hipsCol = c;
      }

    bool rootMoves = false;
    if(rootCol != size_t(-1)) {
      const auto& p0 = clip.xsomaSamples[rootCol].position;
      for(size_t fr = 1; fr < d.numFrames; ++fr) {
        const auto& pf = clip.xsomaSamples[fr * idSize + rootCol].position;
        if(std::fabs(pf.x - p0.x) > 1e-4f || std::fabs(pf.y - p0.y) > 1e-4f || std::fabs(pf.z - p0.z) > 1e-4f) {
          rootMoves = true;
          break;
          }
        }
      }

    if(rootMoves && rootIdx < rigCount) {
      const auto& p0 = clip.xsomaSamples[rootCol].position;
      fkWorld.translate(Vec3(-(localSamples[rootIdx].position.x - p0.x), 0.f, -(localSamples[rootIdx].position.z - p0.z)));
      } else if(d.hasMoveTr && hipsCol != size_t(-1) && hipsIdx < rigCount) {
      const auto& p0 = clip.xsomaSamples[hipsCol].position;
      fkWorld.translate(Vec3(-(localSamples[hipsIdx].position.x - p0.x), 0.f, -(localSamples[hipsIdx].position.z - p0.z)));
      }
    }

  std::array<Matrix4x4, MaxBones> rigWorld{};
  evalFk(xsomaSkel, rigCount, fkWorld, localSamples.data(), rigWorld.data());
  rig.applyTwistsOnly(rigWorld.data(), rigCount);

  return rig.syncSourceFromRig(Matrix4x4::mkIdentity(), rigWorld.data(), rigCount,
                               shadowSkel, outShadowTr, srcCount);
  }

bool XsomaPose::sampleRelative(const RenderRig& rig,
                               const Skeleton& xsomaSkel,
                               const Skeleton& shadowSkel,
                               const Animation::XsomaClipData& clip,
                               float at, size_t from, size_t to,
                               Matrix4x4& out,
                               bool cancelRootMotion) {
  const size_t srcCount = std::min(shadowSkel.nodes.size(), MaxShadowBones);
  if(srcCount == 0 || (from >= srcCount && from != size_t(-1)) || to >= srcCount)
    return false;

  bool isAncestorOrModel = (from == size_t(-1));
  if(!isAncestorOrModel) {
    for(size_t n = to; n < srcCount; n = shadowSkel.nodes[n].parent) {
      if(n == from) {
        isAncestorOrModel = true;
        break;
        }
      if(shadowSkel.nodes[n].parent >= srcCount)
        break;
      }
    }
  if(!isAncestorOrModel)
    return false;

  std::array<Matrix4x4, MaxShadowBones> srcWorld{};
  if(!sampleShadowPose(rig, xsomaSkel, shadowSkel, clip, at, cancelRootMotion, srcWorld.data(), srcCount))
    return false;

  if(from == size_t(-1)) {
    out = srcWorld[to];
    } else {
    Matrix4x4 invFrom = srcWorld[from];
    invFrom.inverse();
    out = invFrom * srcWorld[to];
    }
  return true;
  }

RenderRig::Hands XsomaPose::reachHands(float rigHold, float rigWorld) const {
  if(!reactionIk) {
    const float w = std::max(rigWorld, 0.f);
    return RenderRig::Hands{rigHold, {w, w}, 0.f, 0.f};
    }
  const auto& reach = reactionIk->reach;
  return RenderRig::Hands{
    rigHold,
    {std::max(rigWorld, reach.weight(0)), std::max(rigWorld, reach.weight(1))},
    reach.openHandWeight(0),
    reach.openHandWeight(1)
    };
  }
