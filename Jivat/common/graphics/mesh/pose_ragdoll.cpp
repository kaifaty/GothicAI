#include "pose_internal.h"

#include "savearchive.h"
#include "skeleton.h"
#include "animmath.h"
#include "ikmath.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <stdexcept>

using namespace Tempest;

namespace {

IkMath::Mat3 polarRotation(const Matrix4x4& matrix) {
  // The full local frame can contain shear even when every native body is rigid: differently
  // rotated parts retain the NPC's anisotropic visual scale. Scaled Newton polar iteration
  // yields a proper rotation without replacing that stretch by normalized matrix columns.
  double x[3][3];
  for(int r=0;r<3;++r)
    for(int c=0;c<3;++c)
      x[r][c]=matrix.at(c,r);
  for(int step=0;step<24;++step) {
    const double det=x[0][0]*(x[1][1]*x[2][2]-x[1][2]*x[2][1])-
                     x[0][1]*(x[1][0]*x[2][2]-x[1][2]*x[2][0])+
                     x[0][2]*(x[1][0]*x[2][1]-x[1][1]*x[2][0]);
    if(!std::isfinite(det) || det<=0)
      throw std::runtime_error("Invalid affine ragdoll bone");
    const double inverseTranspose[3][3]={
      {(x[1][1]*x[2][2]-x[1][2]*x[2][1])/det,(x[1][2]*x[2][0]-x[1][0]*x[2][2])/det,(x[1][0]*x[2][1]-x[1][1]*x[2][0])/det},
      {(x[0][2]*x[2][1]-x[0][1]*x[2][2])/det,(x[0][0]*x[2][2]-x[0][2]*x[2][0])/det,(x[0][1]*x[2][0]-x[0][0]*x[2][1])/det},
      {(x[0][1]*x[1][2]-x[0][2]*x[1][1])/det,(x[0][2]*x[1][0]-x[0][0]*x[1][2])/det,(x[0][0]*x[1][1]-x[0][1]*x[1][0])/det}
      };
    double norm=0,inverseNorm=0;
    for(int r=0;r<3;++r)
      for(int c=0;c<3;++c) {
        norm+=x[r][c]*x[r][c]; inverseNorm+=inverseTranspose[r][c]*inverseTranspose[r][c];
        }
    const double scale=std::sqrt(std::sqrt(inverseNorm/norm));
    double change=0;
    for(int r=0;r<3;++r)
      for(int c=0;c<3;++c) {
        const double next=.5*(scale*x[r][c]+inverseTranspose[r][c]/scale);
        change=std::max(change,std::abs(next-x[r][c])); x[r][c]=next;
        }
    if(change<1e-12)
      break;
    }
  IkMath::Mat3 result;
  for(int r=0;r<3;++r)
    for(int c=0;c<3;++c)
      result.m[r][c]=float(x[r][c]);
  return result;
  }

asset::AnimationSample physicalSample(const Matrix4x4& local) {
  asset::AnimationSample out;
  const auto p = IkMath::position(local);
  // MAN samples use the conjugate of the conventional column-vector rotation: mkMatrix writes
  // their rotation transposed. Use the existing post-pass conversion, then undo that convention.
  const auto q = IkMath::toQuat(IkMath::transpose(polarRotation(local)));
  const float length=std::sqrt(q.w*q.w+q.x*q.x+q.y*q.y+q.z*q.z);
  out.position = asset::Vec3(p.x,p.y,p.z);
  out.rotation = asset::Quat(q.w/length,q.x/length,q.y/length,q.z/length);
  return out;
  }

Matrix4x4 physicalStretch(const Matrix4x4& local, const asset::AnimationSample& sample) {
  const auto rigid=mkMatrix(sample);
  double h[3][3] = {};
  for(int c=0;c<3;++c)
    for(int r=0;r<3;++r)
      for(int k=0;k<3;++k)
        h[r][c]+=double(rigid.at(r,k))*double(local.at(c,k));
  auto stretch=Matrix4x4::mkIdentity();
  for(int c=0;c<3;++c)
    for(int r=0;r<3;++r)
      stretch.set(c,r,float(.5*(h[r][c]+h[c][r])));
  return stretch;
  }

bool validStretch(const Matrix4x4& m) {
  for(int c=0;c<4;++c)
    for(int r=0;r<4;++r)
      if(!std::isfinite(m.at(c,r)) || std::abs(m.at(c,r))>1e6f ||
         ((c==3 || r==3) && m.at(c,r)!=(c==3 && r==3 ? 1.f : 0.f)))
        return false;
  for(int c=0;c<3;++c)
    for(int r=0;r<3;++r)
      if(m.at(c,r)!=m.at(r,c))
        return false;
  const double a=m.at(0,0),b=m.at(1,0),c=m.at(2,0),d=m.at(1,1),e=m.at(2,1),f=m.at(2,2);
  return a>0 && a*d-b*b>0 && a*(d*f-e*e)-b*(b*f-c*e)+c*(b*e-c*d)>0;
  }

bool validPhysicalFrame(const Matrix4x4& m) {
  for(int c=0; c<4; ++c)
    for(int r=0; r<4; ++r)
      if(!std::isfinite(m.at(c,r)))
        return false;
  const Vec3 x(m.at(0,0),m.at(0,1),m.at(0,2));
  const Vec3 y(m.at(1,0),m.at(1,1),m.at(1,2));
  const Vec3 z(m.at(2,0),m.at(2,1),m.at(2,2));
  return IkMath::dot(x,IkMath::cross(y,z))>0.f &&
         x.length()<=100.001f && y.length()<=100.001f && z.length()<=100.001f &&
         std::abs(m.at(0,3))<=1e-5f && std::abs(m.at(1,3))<=1e-5f &&
         std::abs(m.at(2,3))<=1e-5f && std::abs(m.at(3,3)-1.f)<=1e-5f;
  }

Matrix4x4 relativeAffine(const Matrix4x4& parent, const Matrix4x4& child) {
  const double a=parent.at(0,0), b=parent.at(1,0), c=parent.at(2,0);
  const double d=parent.at(0,1), e=parent.at(1,1), f=parent.at(2,1);
  const double g=parent.at(0,2), h=parent.at(1,2), i=parent.at(2,2);
  const double det=a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g);
  const double inverse[3][3]={
    {(e*i-f*h)/det,(c*h-b*i)/det,(b*f-c*e)/det},
    {(f*g-d*i)/det,(a*i-c*g)/det,(c*d-a*f)/det},
    {(d*h-e*g)/det,(b*g-a*h)/det,(a*e-b*d)/det}
    };
  auto result=Matrix4x4::mkIdentity();
  for(int col=0;col<4;++col)
    for(int row=0;row<3;++row) {
      double value=0;
      for(int k=0;k<3;++k) {
        const double v=col<3 ? double(child.at(col,k)) : double(child.at(3,k))-parent.at(3,k);
        value+=inverse[row][k]*v;
        }
      result.set(col,row,float(value));
      }
  // Both inputs are affine. A general 4x4 inverse rounds its homogeneous element away from one,
  // which would then multiply the physical parent's large world translation on recomposition.
  return result;
  }

}

Pose::RagdollPtr::~RagdollPtr() = default;

Pose::RagdollPtr::RagdollPtr(const RagdollPtr& other)
  :ptr(other.ptr ? std::make_unique<RagdollState>(*other.ptr) : nullptr) {
  }

Pose::RagdollPtr& Pose::RagdollPtr::operator=(const RagdollPtr& other) {
  if(this==&other)
    return *this;
  if(!other.ptr) {
    ptr.reset();
    } else if(ptr) {
    *ptr = *other.ptr;
    } else {
    ptr = std::make_unique<RagdollState>(*other.ptr);
    }
  return *this;
  }

Pose::RagdollPtr::RagdollPtr(RagdollPtr&&) noexcept = default;
Pose::RagdollPtr& Pose::RagdollPtr::operator=(RagdollPtr&&) noexcept = default;

void Pose::RagdollPtr::reset() noexcept {
  ptr.reset();
  }

Pose::RagdollState& Pose::RagdollPtr::ensure() {
  if(!ptr)
    ptr = std::make_unique<RagdollState>();
  return *ptr;
  }

bool Pose::hasRagdollPose() const {
  return ragdoll && !ragdoll->physical.empty();
  }

bool Pose::isRagdollBlending() const {
  return ragdoll && ragdoll->physicalReturning;
  }

bool Pose::setRagdollPose(const Skeleton* expected, const std::vector<Matrix4x4>& worldBones,
                        const std::vector<size_t>& physicalBones, float weight) {
  if(expected==nullptr || expected!=skeleton || worldBones.size()!=numBones || physicalBones.empty() ||
     !std::isfinite(weight)) {
    clearRagdollPose();
    return false;
    }
  for(const auto i:physicalBones)
    if(i>=numBones || !validPhysicalFrame(worldBones[i])) {
      clearRagdollPose();
      return false;
      }
  if(weight<=0.f) {
    clearRagdollPose();
    return true;
    }
  auto& rd = ragdoll.ensure();
  rd.physical.assign(worldBones.begin(),worldBones.end());
  rd.physicalMask.assign(numBones,0);
  for(const auto i:physicalBones)
    rd.physicalMask[i] = 1;
  rd.physicalWeight = std::min(weight,1.f);
  rd.physicalReturning = false;
  rd.physicalRaw.clear();
  rd.physicalShown.clear();
  rd.physicalTargetNext.clear();
  rd.physicalStretchFrom.clear();
  rd.physicalStretchTarget.clear();
  needToUpdate = true;
  return true;
  }

void Pose::clearRagdollPose(bool blendFromPhysical, uint64_t tickCount) {
  if(blendFromPhysical && ragdoll && !ragdoll->physical.empty() && skeleton!=nullptr && numBones>0) {
    auto& rd = *ragdoll;
    rd.physicalShown.resize(numBones);
    rd.physicalRaw.resize(numBones);
    rd.physicalStretchFrom.resize(numBones);
    rd.physicalStretchTarget.resize(numBones);
    for(size_t i=0; i<numBones; ++i) {
      const auto parent = skeleton->nodes[i].parent;
      Matrix4x4 inv = parent<numBones ? bones.tr[parent] : pos;
      inv.inverse();
      const auto local=inv*bones.tr[i];
      rd.physicalShown[i] = physicalSample(local);
      rd.physicalStretchFrom[i] = physicalStretch(local,rd.physicalShown[i]);
      }
    rd.physicalBlend.reset(numBones);
    std::vector<asset::AnimationSample> previous;
    uint64_t previousTime=0;
    if(rd.physicalPreviousWorld.size()==numBones && rd.physicalCurrentTime>rd.physicalPreviousTime &&
       rd.physicalCurrentTime-rd.physicalPreviousTime<=250 && tickCount>=rd.physicalCurrentTime-rd.physicalPreviousTime) {
      previous.resize(numBones);
      for(size_t i=0;i<numBones;++i) {
        const auto parent=skeleton->nodes[i].parent;
        // Both root samples use the new object frame: rebasing the NPC must not inject velocity.
        Matrix4x4 inv=parent<numBones ? rd.physicalPreviousWorld[parent] : pos;
        inv.inverse();
        previous[i]=physicalSample(inv*rd.physicalPreviousWorld[i]);
        }
      previousTime=tickCount-(rd.physicalCurrentTime-rd.physicalPreviousTime);
      }
    rd.physicalBlend.transitionFrom(rd.physicalShown.data(),numBones,tickCount,
                                    previous.empty() ? nullptr : previous.data(),previousTime);
    if(blend)
      blend->reset(0);
    blend.prepared = false;
    rd.physicalReturning = true;
    rd.physical.clear();
    rd.physicalMask.clear();
    rd.physicalPreviousWorld.clear();
    rd.physicalCurrentWorld.clear();
    rd.physicalPreviousTime=0;
    rd.physicalCurrentTime=0;
    } else {
    ragdoll.reset();
    }
  needToUpdate = true;
  }

void Pose::saveRagdollRecovery(SaveArchive& fout) const {
  const bool returning = isRagdollBlending();
  fout.write(returning);
  if(!returning)
    return;
  const auto& rd = *ragdoll;
  fout.write(uint16_t(3),skeleton->name(),uint32_t(numBones));
  for(const auto& i:rd.physicalShown)
    fout.write(i);
  for(const auto& i:rd.physicalStretchFrom)
    fout.write(i);
  rd.physicalBlend.saveExternal(fout);
  }

void Pose::loadRagdollRecovery(SaveArchive& fin) {
  clearRagdollPose();
  bool returning = false;
  fin.read(returning);
  if(!returning)
    return;
  std::string name;
  uint32_t count = 0;
  uint16_t version=0;
  uint32_t nameSize=0;
  fin.read(version,nameSize);
  if((version!=2 && version!=3) || nameSize==0 || nameSize>512)
    throw std::runtime_error("Unsupported ragdoll return entry");
  name.resize(nameSize);
  fin.readBytes(name.data(),name.size());
  fin.read(count);
  if(skeleton==nullptr || name!=skeleton->name() || count!=numBones || count==0)
    throw std::runtime_error("Ragdoll return skeleton mismatch");
  auto state = std::make_unique<RagdollState>();
  state->physicalShown.resize(count);
  state->physicalRaw.resize(count);
  state->physicalStretchFrom.resize(count);
  state->physicalStretchTarget.resize(count);
  for(auto& i:state->physicalShown) {
    fin.read(i);
    if(!validPhysicalFrame(mkMatrix(i)))
      throw std::runtime_error("Invalid ragdoll return pose");
    }
  for(auto& m:state->physicalStretchFrom) {
    fin.read(m);
    if(!validStretch(m))
      throw std::runtime_error("Invalid ragdoll return stretch");
    }
  state->physicalBlend.loadExternal(fin,numBones,version>=3);
  state->physicalReturning = true;
  ragdoll.ptr = std::move(state);
  if(blend)
    blend->reset(0);
  blend.prepared = false;
  needToUpdate = true;
  }

void Pose::applyRagdollPose() {
  // Recover finished local relations before adding the large world translation. World-space
  // parent/child matrices have already rounded their attachment positions by that point: even a
  // double inverse cannot recover them. Replay the same procedural state on a private pose at the
  // origin, retaining the object's complete basis and the IK's original absolute ground offset.
  auto& rd = *ragdoll;
  if(!rd.originScratch)
    rd.originScratch = std::make_unique<Pose>();
  Pose& local = *rd.originScratch;
  local.copyOriginReplayFrom(*this);
  auto object=pos;
  object.set(3,0,0.f);
  object.set(3,1,0.f);
  object.set(3,2,0.f);
  local.mkSkeleton(object,pos.at(3,1));
  rd.doneScratch.assign(numBones,0);
  for(size_t i=0; i<numBones; ++i)
    applyRagdollPose(i,local.bones.tr,rd.doneScratch.data());
  if(rd.physicalCurrentWorld.size()==numBones && lastUpdate>rd.physicalCurrentTime) {
    rd.physicalPreviousWorld.swap(rd.physicalCurrentWorld);
    rd.physicalPreviousTime=rd.physicalCurrentTime;
    }
  if(numBones>0)
    rd.physicalCurrentWorld.assign(bones.tr,bones.tr+numBones); else
    rd.physicalCurrentWorld.clear();
  rd.physicalCurrentTime=lastUpdate;
  }

void Pose::applyRagdollPose(size_t i, const Matrix4x4* animated, uint8_t* done) {
  if(done[i])
    return;
  const size_t parent = skeleton->nodes[i].parent;
  if(parent<numBones)
    applyRagdollPose(parent,animated,done);
  const auto& rd = *ragdoll;
  if(rd.physicalMask[i]) {
    bones.tr[i] = rd.physicalWeight>=1.f ? rd.physical[i] : IkMath::blend(bones.tr[i],rd.physical[i],rd.physicalWeight);
    } else if(parent<numBones) {
    bones.tr[i] = bones.tr[parent]*relativeAffine(animated[parent],animated[i]);
    }
  done[i] = 1;
  }

void Pose::applyRagdollReturn() {
  auto& rd = *ragdoll;
  if(numBones>0)
    rd.animatedScratch.assign(bones.tr,bones.tr+numBones); else
    rd.animatedScratch.clear();
  for(size_t i=0; i<numBones; ++i) {
    const auto parent = skeleton->nodes[i].parent;
    Matrix4x4 inv = parent<numBones ? bones.tr[parent] : pos;
    inv.inverse();
    const auto local=inv*bones.tr[i];
    rd.physicalRaw[i] = physicalSample(local);
    rd.physicalStretchTarget[i] = physicalStretch(local,rd.physicalRaw[i]);
    }
  if(rd.physicalBlend.hasExternalSeed()) {
    // Sample the same finished animation slightly ahead on a private value copy. This includes
    // root-motion cancellation and post-passes without advancing game state or firing events.
    if(!rd.futureScratch)
      rd.futureScratch = std::make_unique<Pose>();
    Pose& future = *rd.futureScratch;
    {
      struct RestoreRagdoll final {
        RagdollPtr& dst;
        RagdollPtr  saved;
        ~RestoreRagdoll() { dst = std::move(saved); }
        } guard{ragdoll, std::move(ragdoll)};
      future = *this;
    }
    future.deferSkeleton = false;
    future.needToUpdate  = true;
    if(future.blend)
      future.blend->reset(0);
    future.blend.prepared = false;
    future.update(lastUpdate+1,true);
    rd.physicalTargetNext.resize(numBones);
    for(size_t i=0;i<numBones;++i) {
      const auto parent=skeleton->nodes[i].parent;
      Matrix4x4 inv=parent<numBones ? future.bones.tr[parent] : future.pos;
      inv.inverse();
      rd.physicalTargetNext[i]=physicalSample(inv*future.bones.tr[i]);
      }
    rd.physicalBlend.setExternalTarget(rd.physicalRaw.data(),rd.physicalTargetNext.data(),numBones,1000.f);
    }
  rd.physicalReturning = rd.physicalBlend.apply(rd.physicalRaw.data(),rd.physicalShown.data(),numBones,lastUpdate);
  const float affineWeight=rd.physicalBlend.externalWeight(lastUpdate);
  rd.doneScratch.assign(numBones,0);
  auto bone = [&](auto&& self, size_t i) -> void {
    if(rd.doneScratch[i])
      return;
    const auto parent = skeleton->nodes[i].parent;
    if(parent<numBones)
      self(self,parent);
    auto stretch=Matrix4x4::mkIdentity();
    for(int c=0;c<3;++c)
      for(int r=0;r<3;++r)
        stretch.set(c,r,rd.physicalStretchTarget[i].at(c,r)*(1.f-affineWeight)+rd.physicalStretchFrom[i].at(c,r)*affineWeight);
    bones.tr[i] = (parent<numBones ? bones.tr[parent] : pos)*(mkMatrix(rd.physicalShown[i])*stretch);
    rd.doneScratch[i] = 1;
    };
  if(rd.physicalReturning)
    for(size_t i=0; i<numBones; ++i)
      bone(bone,i);
  if(rd.physicalReturning) {
    bool finite=true;
    for(size_t b=0;b<numBones;++b)
      for(size_t i=0;i<16;++i)
        finite &= std::isfinite(bones.tr[b].data()[i]);
    if(!finite) {
      // Individually finite affine locals in a damaged archive can still overflow their hierarchy.
      // Restore the whole finished animation transactionally before any bone reaches rendering.
      if(numBones>0)
        std::copy_n(rd.animatedScratch.data(),numBones,bones.tr);
      rd.physicalReturning=false;
      }
    }
  if(!rd.physicalReturning) {
    // Record the current animation as the ordinary driver's starting point, so a later switch
    // gets its usual transition without resurrecting an offset from before the body fell.
    if(blend && blend.prepared)
      blend->apply(bones.raw,bones.base,numBones,lastUpdate);
    ragdoll.reset();
    }
  }
