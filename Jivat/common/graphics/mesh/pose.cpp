#include "pose_internal.h"

#include <Tempest/Log>

#include "savearchive.h"
#include "skeleton.h"
#include "animmath.h"
#include "xsoma_pose.h"
#include "xsoma_sidecar.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <new>
#include <type_traits>

using namespace Tempest;

namespace {

constexpr size_t alignUp(size_t value, size_t alignment) noexcept {
  return (value + (alignment - 1)) & ~(alignment - 1);
  }

}

Pose::BlendPtr::~BlendPtr() = default;

Pose::BlendPtr::BlendPtr(const BlendPtr& other)
  :ptr((other.ptr && other.prepared) ? std::make_unique<AnimBlend>(*other.ptr) : nullptr),
   prepared(other.ptr && other.prepared),
   log(other.log),
   weaponBody(other.weaponBody) {
  }

Pose::BlendPtr& Pose::BlendPtr::operator=(const BlendPtr& other) {
  if(this==&other)
    return *this;
  if(!other.ptr || !other.prepared) {
    if(ptr)
      ptr->reset(0);
    prepared   = false;
    log        = other.log;
    weaponBody = other.weaponBody;
    return *this;
    }
  if(ptr) {
    *ptr = *other.ptr;
    } else {
    ptr = std::make_unique<AnimBlend>(*other.ptr);
    }
  prepared   = true;
  log        = other.log;
  weaponBody = other.weaponBody;
  return *this;
  }

Pose::BlendPtr::BlendPtr(BlendPtr&& other) noexcept
  :ptr(std::move(other.ptr)),
   prepared(other.prepared),
   log(other.log),
   weaponBody(other.weaponBody) {
  other.prepared = false;
  }

Pose::BlendPtr& Pose::BlendPtr::operator=(BlendPtr&& other) noexcept {
  if(this==&other)
    return *this;
  ptr        = std::move(other.ptr);
  prepared   = other.prepared;
  log        = other.log;
  weaponBody = other.weaponBody;
  other.prepared = false;
  return *this;
  }

void Pose::BlendPtr::reset() noexcept {
  ptr.reset();
  prepared = false;
  }

AnimBlend& Pose::BlendPtr::ensure() {
  if(!ptr)
    ptr = std::make_unique<AnimBlend>();
  return *ptr;
  }

AnimBlend& Pose::ensureBlend() {
  auto& b = blend.ensure();
  if(!blend.prepared) {
    b.reset(numBones);
    b.setWeaponBody(blend.weaponBody);
    b.setLog(blend.log);
    blend.prepared = true;
    }
  return b;
  }

Pose::BoneSlab::~BoneSlab() {
  clear();
  }

Pose::BoneSlab::BoneSlab(const BoneSlab& other) {
  if(other.count==0)
    return;
  allocate(other.count);
  count = other.count;
  std::copy_n(other.tr,         count, tr);
  std::copy_n(other.base,       count, base);
  std::copy_n(other.raw,        count, raw);
  std::copy_n(other.hasSamples, count, hasSamples);
  }

Pose::BoneSlab& Pose::BoneSlab::operator=(const BoneSlab& other) {
  if(this==&other)
    return *this;
  if(other.count==0) {
    clear();
    return *this;
    }
  if(capacity<other.count)
    allocate(other.count);
  count = other.count;
  std::copy_n(other.tr,         count, tr);
  std::copy_n(other.base,       count, base);
  std::copy_n(other.raw,        count, raw);
  std::copy_n(other.hasSamples, count, hasSamples);
  return *this;
  }

Pose::BoneSlab::BoneSlab(BoneSlab&& other) noexcept
  :count(other.count), capacity(other.capacity), bytes(other.bytes), storage(other.storage),
   tr(other.tr), base(other.base), raw(other.raw), hasSamples(other.hasSamples) {
  other.count      = 0;
  other.capacity   = 0;
  other.bytes      = 0;
  other.storage    = nullptr;
  other.tr         = nullptr;
  other.base       = nullptr;
  other.raw        = nullptr;
  other.hasSamples = nullptr;
  }

Pose::BoneSlab& Pose::BoneSlab::operator=(BoneSlab&& other) noexcept {
  if(this==&other)
    return *this;
  clear();
  count      = other.count;
  capacity   = other.capacity;
  bytes      = other.bytes;
  storage    = other.storage;
  tr         = other.tr;
  base       = other.base;
  raw        = other.raw;
  hasSamples = other.hasSamples;
  other.count      = 0;
  other.capacity   = 0;
  other.bytes      = 0;
  other.storage    = nullptr;
  other.tr         = nullptr;
  other.base       = nullptr;
  other.raw        = nullptr;
  other.hasSamples = nullptr;
  return *this;
  }

void Pose::BoneSlab::allocate(size_t cap) {
  clear();
  if(cap==0)
    return;
  static_assert(std::is_trivially_copyable_v<Tempest::Matrix4x4>);
  static_assert(std::is_trivially_destructible_v<Tempest::Matrix4x4>);
  static_assert(std::is_trivially_copyable_v<asset::AnimationSample>);
  static_assert(std::is_trivially_destructible_v<asset::AnimationSample>);
  static_assert(std::is_trivially_copyable_v<SampleStatus>);
  static_assert(std::is_trivially_destructible_v<SampleStatus>);

  const size_t offTr   = 0;
  const size_t offBase = alignUp(offTr   + cap*sizeof(Tempest::Matrix4x4),     alignof(asset::AnimationSample));
  const size_t offRaw  = alignUp(offBase + cap*sizeof(asset::AnimationSample), alignof(asset::AnimationSample));
  const size_t offHas  = offRaw + cap*sizeof(asset::AnimationSample);
  const size_t total   = alignUp(offHas  + cap*sizeof(SampleStatus),           Align);

  void* mem     = ::operator new(total, std::align_val_t{Align});
  auto* bytePtr = static_cast<std::byte*>(mem);
  storage    = mem;
  capacity   = cap;
  bytes      = total;
  tr         = reinterpret_cast<Tempest::Matrix4x4*>(bytePtr + offTr);
  base       = reinterpret_cast<asset::AnimationSample*>(bytePtr + offBase);
  raw        = reinterpret_cast<asset::AnimationSample*>(bytePtr + offRaw);
  hasSamples = reinterpret_cast<SampleStatus*>(bytePtr + offHas);
  std::uninitialized_value_construct_n(tr,         cap);
  std::uninitialized_value_construct_n(base,       cap);
  std::uninitialized_value_construct_n(raw,        cap);
  std::uninitialized_value_construct_n(hasSamples, cap);
  }

void Pose::BoneSlab::clear() noexcept {
  if(storage!=nullptr) {
    ::operator delete(storage, std::align_val_t{Align});
    storage    = nullptr;
    tr         = nullptr;
    base       = nullptr;
    raw        = nullptr;
    hasSamples = nullptr;
    count      = 0;
    capacity   = 0;
    bytes      = 0;
    } else {
    count = 0;
    }
  }

void Pose::BoneSlab::reset(size_t newCount) {
  if(newCount==0) {
    clear();
    return;
    }
  if(capacity!=newCount)
    allocate(newCount);
  count = newCount;
  for(size_t i=0; i<count; ++i) {
    tr[i].identity();
    base[i]       = {};
    raw[i]        = {};
    hasSamples[i] = S_None;
    }
  }

void Pose::BoneSlab::growPreserve(size_t newCount) {
  if(newCount<=count)
    return;
  if(newCount<=capacity) {
    for(size_t i=count; i<newCount; ++i) {
      tr[i].identity();
      base[i]       = {};
      raw[i]        = {};
      hasSamples[i] = S_None;
      }
    count = newCount;
    return;
    }
  BoneSlab grown;
  grown.allocate(newCount);
  grown.count = newCount;
  if(count>0) {
    std::copy_n(tr,         count, grown.tr);
    std::copy_n(base,       count, grown.base);
    std::copy_n(raw,        count, grown.raw);
    std::copy_n(hasSamples, count, grown.hasSamples);
    }
  for(size_t i=count; i<newCount; ++i) {
    grown.tr[i].identity();
    grown.base[i]       = {};
    grown.raw[i]        = {};
    grown.hasSamples[i] = S_None;
    }
  *this = std::move(grown);
  }

void Pose::BoneSlab::copyOriginReplayFrom(const BoneSlab& other) {
  if(other.count==0) {
    count = 0;
    return;
    }
  if(capacity<other.count)
    allocate(other.count);
  count = other.count;
  std::copy_n(other.hasSamples, count, hasSamples);
  std::copy_n(other.base,       count, base);
  std::copy_n(other.tr,         count, tr);
  }

Pose::Pose() = default;

Pose::~Pose() = default;
Pose::Pose(const Pose&) = default;
Pose& Pose::operator=(const Pose&) = default;
Pose::Pose(Pose&&) noexcept = default;
Pose& Pose::operator=(Pose&&) noexcept = default;

// Origin replay starts from the already sampled, blended pose. It needs the
// retained procedural state, but never reads animation layers, blend drivers,
// or the physical/recovery histories that a complete Pose copy would allocate.
Pose::Pose(const Pose& source, OriginReplayTag)
  :skeleton(source.skeleton), trackAimMetrics(source.trackAimMetrics),
   trackBowDrawMetrics(source.trackBowDrawMetrics), captureFootIkAnkles(source.captureFootIkAnkles),
   trY(source.trY), flag(source.flag),
   lastUpdate(source.lastUpdate), headRotX(source.headRotX), headRotY(source.headRotY),
   rootShift(source.rootShift), groundIk(source.groundIk),
   archery(source.archery), numBones(source.numBones), pos(source.pos) {
  if(source.reactionIk && (!source.reactionIk->gaze.isIdle() || source.reactionIk->flinch.isActive())) {
    auto& dst = reactionIk.ensure();
    dst.gaze   = source.reactionIk->gaze;
    dst.flinch = source.reactionIk->flinch;
    }
  bones.copyOriginReplayFrom(source.bones);
  }

void Pose::copyOriginReplayFrom(const Pose& source) {
  skeleton            = source.skeleton;
  trackAimMetrics     = source.trackAimMetrics;
  trackBowDrawMetrics = source.trackBowDrawMetrics;
  captureFootIkAnkles = source.captureFootIkAnkles;
  trY                 = source.trY;
  flag                = source.flag;
  lastUpdate          = source.lastUpdate;
  headRotX            = source.headRotX;
  headRotY            = source.headRotY;
  rootShift           = source.rootShift;
  groundIk            = source.groundIk;
  if(source.reactionIk && (!source.reactionIk->gaze.isIdle() || source.reactionIk->flinch.isActive())) {
    auto& dst = reactionIk.ensure();
    dst.gaze   = source.reactionIk->gaze;
    dst.flinch = source.reactionIk->flinch;
    dst.reach  = Reach();
    } else {
    reactionIk.reset();
    }
  archery             = source.archery;
  numBones            = source.numBones;
  pos                 = source.pos;
  bones.copyOriginReplayFrom(source.bones);
  }

uint8_t Pose::calcAniComb(const Vec3& dpos, float rotation) {
  float   l   = std::sqrt(dpos.x*dpos.x+dpos.z*dpos.z);

  float   dir = 180.f*std::atan2(dpos.z,dpos.x)/float(M_PI);
  float   aXZ = (rotation-dir);
  float   aY  = -std::atan2(dpos.y,l)*180.f/float(M_PI);

  uint8_t cx  = (aXZ<-30.f) ? 0 : (aXZ<=30.f ? 1 : 2);
  uint8_t cy  = (aY <-45.f) ? 0 : (aY <=45.f ? 1 : 2);

  // sides angle: +/- 30 height angle: +/- 45
  return uint8_t(1u+cy*3u+cx);
  }

uint8_t Pose::calcAniCombVert(const Vec3& dpos) {
  float   l  = std::sqrt(dpos.x*dpos.x+dpos.z*dpos.z);
  float   aY = 180.f*std::atan2(dpos.y,l)/float(M_PI);
  uint8_t cy = (aY <-25.f) ? 0 : (aY <=25.f ? 1 : 2);

  if(dpos.y<-50)
    cy = 0;
  if(dpos.y>50)
    cy = 2;

  // height angle: +/- 25
  return uint8_t(cy+1u);
  }

void Pose::save(SaveArchive &fout) {
  uint8_t sz=uint8_t(lay.size());
  fout.write(sz);
  for(auto& i:lay) {
    // the speed is not saved, a load gives the layer its animation's own (a hit stop or setLayerSpeed
    // is lost): write the start that shows the same frame at that speed
    uint64_t    start = i.sAnim;
    const float k     = speedOf(i.seq);
    if(i.speed!=k && lastUpdate>i.sAnim) {
      const double back = double(layerTime(i,lastUpdate)-i.sAnim)/double(k);
      if(back<double(lastUpdate))
        start = lastUpdate-uint64_t(back);
      }
    fout.write(i.seq->name,start,uint32_t(i.bs));
    }
  fout.write(lastUpdate);
  fout.write(combo.bits);
  fout.write(rotation ? rotation->name : "");
  fout.write(itemUseSt,itemUseDestSt);
  fout.write(headRotX,headRotY);

  const size_t n = std::min<size_t>(bones.count, MaxSkeletalNodes);
  for(size_t i=0; i<n; ++i)
    fout.write(uint8_t(bones.hasSamples[i]));
  for(size_t i=n; i<MaxSkeletalNodes; ++i)
    fout.write(uint8_t(S_None));

  const asset::AnimationSample zeroSample{};
  for(size_t i=0; i<n; ++i)
    fout.write(bones.base[i]);
  for(size_t i=n; i<MaxSkeletalNodes; ++i)
    fout.write(zeroSample);

  for(size_t i=0; i<n; ++i)
    fout.write(bones.raw[i]);
  for(size_t i=n; i<MaxSkeletalNodes; ++i)
    fout.write(zeroSample);

  const Matrix4x4 padMat = skeleton!=nullptr ? Matrix4x4::mkIdentity() : Matrix4x4{};
  for(size_t i=0; i<n; ++i)
    fout.write(bones.tr[i]);
  for(size_t i=n; i<MaxSkeletalNodes; ++i)
    fout.write(padMat);
  }

void Pose::load(SaveArchive &fin, const AnimationSolver& solver) {
  clearRagdollPose();
  releaseSamples();
  groundIk.reset();
  reactionIk.reset();
  archery.reset();
  trackAimMetrics = true;
  trackBowDrawMetrics = true;
  captureFootIkAnkles = true;
  std::string name;
  uint8_t     sz = uint8_t(lay.size());

  fin.read(sz);
  lay.resize(sz);
  for(auto& i:lay) {
    fin.read(name,i.sAnim,reinterpret_cast<uint32_t&>(i.bs));
    i.sOrigin = i.sAnim;
    i.seq = solver.solveFrm(name);
    }
  fin.read(lastUpdate);
  fin.read(combo.bits);
  removeIf(lay,[](const Layer& l){
    return l.seq==nullptr;
    });
  fin.read(name);
  for(auto& i:lay) {
    if(i.seq->name==name)
      rotation = i.seq;
    }
  fin.read(itemUseSt,itemUseDestSt);
  hasEvents = 0;
  hasNonGroundEvents = 0;
  isFlyCombined = 0;
  hasTransitions = 0;
  hasPfx = 0;
  for(auto& i:lay)
    onAddLayer(i);
  updateLayerCache();
  fin.read(headRotX,headRotY);
  needToUpdate = true;

  numBones = skeleton==nullptr ? 0 : skeleton->nodes.size();
  bones.reset(numBones);
  const size_t n = std::min<size_t>(numBones, MaxSkeletalNodes);
  uint8_t dummySampleStatus = 0;
  for(size_t i=0; i<MaxSkeletalNodes; ++i) {
    if(i<n)
      fin.read(reinterpret_cast<uint8_t&>(bones.hasSamples[i])); else
      fin.read(dummySampleStatus);
    }
  asset::AnimationSample dummySample{};
  for(size_t i=0; i<MaxSkeletalNodes; ++i) {
    if(i<n)
      fin.read(bones.base[i]); else
      fin.read(dummySample);
    }
  for(size_t i=0; i<MaxSkeletalNodes; ++i) {
    if(i<n)
      fin.read(bones.raw[i]); else
      fin.read(dummySample);
    }
  Matrix4x4 dummyMat{};
  for(size_t i=0; i<MaxSkeletalNodes; ++i) {
    if(i<n)
      fin.read(bones.tr[i]); else
      fin.read(dummyMat);
    }
  ++trRevision;
  if(numBones==0)
    blend.reset();
  else if(blend)
    blend->reset(0);
  blend.prepared = false;
  }

void Pose::setFlags(Pose::Flags f) {
  flag         = f;
  needToUpdate = true;
  }

void Pose::setUseXsomaSidecars(bool enable) {
  if(useXsomaSidecars==enable)
    return;
  useXsomaSidecars = enable;
  releaseSamples();
  needToUpdate = true;
  hasEvents = hasNonGroundEvents = hasTransitions = hasPfx = 0;
  for(const auto& l:lay) {
    if(hasLayerEvents(l))          ++hasEvents;
    if(hasLayerNonGroundEvents(l)) ++hasNonGroundEvents;
    if(isTransitionSeq(l.seq))     ++hasTransitions;
    if(l.seq!=nullptr && (l.seq->data!=nullptr || (useXsomaSidecars && l.seq->xsoma!=nullptr)) && !seqData(l.seq).pfx.empty()) ++hasPfx;
    }
  updateLayerCache();
  }

void Pose::setXsomaShadowRig(const RenderRig* rig, const Skeleton* xsomaSkel) {
  xsomaShadowRig  = rig;
  xsomaShadowSkel = xsomaSkel;
  }

void Pose::applyShadowTransforms(const Tempest::Matrix4x4* shadowTr, size_t count) {
  if(skeleton==nullptr || shadowTr==nullptr || count<numBones || numBones==0 || bones.count<numBones)
    return;
  std::copy_n(shadowTr,numBones,bones.tr);
  ++trRevision;
  skeletonDirty = false;
  }

void Pose::setSkeleton(const Skeleton* sk) {
  if(skeleton==sk && (sk==nullptr || bones.count>=sk->tr.size()))
    return;
  clearRagdollPose();
  releaseSamples();
  groundIk.reset();
  reactionIk.reset();
  archery.reset();
  trackAimMetrics = true;
  trackBowDrawMetrics = true;
  skeleton = sk;
  // another body: nothing is left of the last one's root on its curve
  rootNow   = rootShown = RootDriver();
  rootShift = rootCarry = Vec3();
  if(skeleton!=nullptr) {
    numBones = skeleton->tr.size();
    } else {
    numBones = 0;
    }
  bones.reset(numBones);
  ++trRevision;
  blend.weaponBody = (skeleton!=nullptr && skeleton->findNode("ZS_RIGHTHAND")<skeleton->nodes.size());
  if(numBones==0)
    blend.reset();
  else if(blend)
    blend->reset(0);
  blend.prepared = false;
  trY          = skeleton==nullptr ? 0.f : skeleton->rootTr.y;
  needToUpdate = true;
  if(lay.size()>0) //TODO
    Log::d("WARNING: ",__func__," animation adjustment is not implemented");
  for(const auto& layer:lay)
    recordLogicalInput(LogicalInput::Kind::LayerRemove,&layer,lastUpdate);
  lay.clear();
  hasEvents = 0;
  hasNonGroundEvents = 0;
  isFlyCombined = 0;
  hasTransitions = 0;
  hasPfx = 0;
  updateLayerCache();

  if(skeleton!=nullptr)
    mkSkeleton(Matrix4x4::mkIdentity());
  }

const Pose::Layer* Pose::rootLayer() const {
  for(size_t i=lay.size(); i>0; ) {
    --i;
    if(seqData(lay[i].seq).hasMoveTr)
      return &lay[i];
    }
  return nullptr;
  }

Tempest::Vec3 Pose::animMoveSpeed(uint64_t tickCount, uint64_t dt) const {
  // steps with the bow drawn: the legs' own
  const Tempest::Vec3 steps = (archery && archery->walk.isActive()) ? archery->walk.move(dt) : Tempest::Vec3();
  const auto* lx = rootLayer();
  if(lx==nullptr || lx->seq->reloadAnim)
    return steps;
  // From the layer's time at both ends of the step: cutting dt*speed to a whole millisecond on its own
  // would lose a part of the way in every step, the more the shorter the step is.
  const uint64_t from = layerTime(*lx,tickCount), to = layerTime(*lx,tickCount+dt);
  return lx->seq->speed(from-lx->sAnim,to-from,useXsomaSidecars) + steps;
  }

bool Pose::isMoveHeld(uint64_t tickCount, uint64_t dt) const {
  const auto* lx = rootLayer();
  return lx!=nullptr && !lx->seq->reloadAnim && layerTime(*lx,tickCount)==layerTime(*lx,tickCount+dt);
  }

bool Pose::isSettledStatic() const {
  if(lastUpdate==0 || trRevision==0 || needToUpdate || pendingLayerPose || blendingLayerPose ||
     hasRagdollPose() || isRagdollBlending() || stopUntil!=0 || hasLayerTickWork() ||
     haltSeq!=nullptr || rootCarry!=Vec3())
    return false;
  for(const auto& i:lay) {
    const Animation::Sequence* seq = i.seq;
    if(0<i.comb && i.comb<=i.seq->comb.size()) {
      if(auto sx = i.seq->comb[size_t(i.comb-1)])
        seq = sx;
      }
    if(seq==nullptr || (seq->data==nullptr && !(useXsomaSidecars && seq->xsoma!=nullptr)) || isTransitionSeq(seq))
      return false;
    const auto& d = seqData(seq);
    if(d.numFrames>1 || !d.sfx.empty() || !d.gfx.empty() || !d.pfx.empty())
      return false;
    }
  return true;
  }

bool Pose::isInAnim(std::string_view sq) const {
  for(auto& i:lay)
    if(i.seq->name==sq)
      return true;
  return false;
  }

bool Pose::isInAnim(const Animation::Sequence *sq) const {
  for(auto& i:lay)
    if(i.seq==sq)
      return true;
  return false;
  }

bool Pose::hasAnim() const {
  return lay.size()>0;
  }

uint64_t Pose::animationTotalTime() const {
  uint64_t ret=0;
  for(auto& i:lay)
    ret = std::max(ret,uint64_t(i.seq->totalTime(useXsomaSidecars)/i.speed));
  return ret;
  }

uint64_t Pose::atkTotalTime() const {
  uint16_t comboLen = combo.len();
  uint64_t ret=0;
  for(auto& i:lay)
    ret = std::max(ret,uint64_t(float(i.seq->atkTotalTime(comboLen,useXsomaSidecars))/i.speed));
  return ret;
  }

std::string Pose::animNames() const {
  std::string s;
  for(auto& i:lay)
    if(i.seq!=nullptr)
      s += (s.empty() ? "" : " ") + i.seq->name;
  return s;
  }

bool Pose::animRelative(std::string_view name, float at, size_t from, size_t to, Tempest::Matrix4x4& out) const {
  // from==size_t(-1) gives the model frame: the chain then includes the root's own sample
  if(skeleton==nullptr || (from>=skeleton->nodes.size() && from!=size_t(-1)) || to>=skeleton->nodes.size())
    return false;
  const Animation::Sequence* seq = nullptr;
  for(auto& i:lay)
    if(i.seq->name==name)
      seq = i.seq;
  if(seq==nullptr)
    return false;
  if(useXsomaSidecars && seq->xsoma!=nullptr && xsomaShadowRig!=nullptr && xsomaShadowSkel!=nullptr)
    return XsomaPose::sampleRelative(*xsomaShadowRig,*xsomaShadowSkel,*skeleton,*seq->xsoma,at,from,to,out);
  if(seq->data==nullptr)
    return false;
  auto&        d      = *seq->data;
  const size_t idSize = d.nodeIndex.size();
  const auto lease = samplesFor(d);
  if(!lease || d.numFrames==0 || idSize==0 || lease.samples.size()<size_t(d.numFrames)*idSize)
    return false;
  const float  f  = std::clamp(at,0.f,1.f)*float(d.numFrames-1);
  const size_t fa = std::min(size_t(f),size_t(d.numFrames-1));
  const size_t fb = std::min(fa+1,size_t(d.numFrames-1));
  const float  a  = f-float(fa);
  auto local = [&](size_t node) {
    for(size_t i=0; i<idSize; ++i)
      if(d.nodeIndex[i]==node)
        return mkMatrix(mix(lease.samples[fa*idSize+i],lease.samples[fb*idSize+i],a));
    return skeleton->nodes[node].tr;
    };
  Tempest::Matrix4x4 m;
  m.identity();
  for(size_t n=to; n!=from; n=skeleton->nodes[n].parent) {
    if(n>=skeleton->nodes.size())
      return false;
    m = local(n)*m;
    }
  out = m;
  return true;
  }

bool Pose::isOwnReload() const {
  for(auto& i:lay)
    if(i.seq->ownReload)
      return true;
  return false;
  }

float Pose::animDuration(std::string_view name) const {
  for(auto& i:lay)
    if(i.seq->name==name)
      return i.seq->totalTime(useXsomaSidecars)/1000.f/i.speed;
  return 0;
  }

float Pose::animProgress(std::string_view name, uint64_t tickCount) const {
  for(auto& i:lay)
    if(i.seq->name==name) {
      const float total = i.seq->totalTime(useXsomaSidecars);
      if(total<=0.f)
        return 1;
      return std::clamp(float(layerTime(i,tickCount)-i.sAnim)/total, 0.f, 1.f);
      }
  return -1;
  }

const Matrix4x4* Pose::transform() const {
  return bones.tr;
  }

Pose::Probe Pose::playerProbe;
Pose::Probe Pose::subjectProbe;
const void* Pose::probeNpc = nullptr;

void Pose::probe(Probe& p) {
  p.layers.clear();
  for(auto& i:lay) {
    if(!p.layers.empty())
      p.layers += '+';
    p.layers += i.seq->name;
    p.layers += ':' + std::to_string(i.seq->blendIn) + '/' + std::to_string(i.seq->blendOut);
    }
  if(blend && blend.prepared)
    blend->probe(p.blend);
  else {
    p.blend = {};
    p.blend.valid = (numBones>0);
    }
  p.valid    = skeleton!=nullptr;
  p.skeleton = skeleton;
  p.numBones = skeleton!=nullptr ? std::min(numBones,skeleton->nodes.size()) : 0;
  if(!p.valid)
    return;

  // the bones as the animation has them, without the object matrix, the root moved to x=z=0
  // like mkSkeleton does
  auto&     nodes = skeleton->nodes;
  Matrix4x4 m[MaxSkeletalNodes];
  bool      done[MaxSkeletalNodes] = {};
  const Matrix4x4 root = rootNode();
  Matrix4x4 org = Matrix4x4::mkIdentity();
  org.translate(Vec3(rootShift.x-root.at(3,0),0,rootShift.z-root.at(3,2)));

  for(size_t i=0; i<p.numBones; ++i) {
    // parents first, whatever the order of the nodes
    size_t chain[MaxSkeletalNodes];
    size_t n = 0;
    for(size_t b=i; b<p.numBones && !done[b] && n<p.numBones; b=nodes[b].parent)
      chain[n++] = b;
    while(n>0) {
      const size_t b      = chain[--n];
      const size_t parent = nodes[b].parent;
      const auto   mat    = (b<bones.count && bones.hasSamples[b]) ? mkMatrix(bones.base[b]) : nodes[b].tr;
      m[b]    = (parent<p.numBones ? m[parent] : org)*mat;
      done[b] = true;
      }
    p.joint[i] = Vec3(m[i].at(3,0),m[i].at(3,1),m[i].at(3,2));
    }
  }

template<class T, class F>
void Pose::removeIf(T &t, F f) {
  size_t ret=0;
  for(size_t i=0;i<t.size();++i) {
    if( !f(t[i]) ) {
      if(ret!=i)
        t[ret] = t[i];
      ret++;
      }
    }
  t.resize(ret);
  }
