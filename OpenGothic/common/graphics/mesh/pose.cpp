#include "pose.h"

#include <Tempest/Log>

#include "utils/string_frm.h"
#include "savearchive.h"
#include "skeleton.h"
#include "animmath.h"
#include "animsample.h"
#include "ikmath.h"
#include "stopfoot.h"
#include "xsoma_pose.h"
#include "xsoma_sidecar.h"

#include <bit>
#include <cmath>
#include <cstdlib>
#include <stdexcept>

#if defined(__SSE2__)
#include <emmintrin.h>
#elif defined(__ARM_NEON)
#include <arm_neon.h>
#endif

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

Pose::Pose() {
  lay.reserve(4);
  }

// Origin replay starts from the already sampled, blended pose. It needs the
// retained procedural state, but never reads animation layers, blend drivers,
// or the physical/recovery histories that a complete Pose copy would allocate.
Pose::Pose(const Pose& source, OriginReplayTag)
  :skeleton(source.skeleton), trY(source.trY), flag(source.flag), lastUpdate(source.lastUpdate),
   headRotX(source.headRotX), headRotY(source.headRotY), rootShift(source.rootShift),
   ik(source.ik), gaze(source.gaze), lean(source.lean), aim(source.aim),
   walk(source.walk), bowDraw(source.bowDraw), flinch(source.flinch),
   numBones(source.numBones), pos(source.pos) {
  // Preserve the full bank: ordered hierarchy construction may read a parent
  // below MAX_NUM_SKELETAL_NODES even when it is outside the current bone count.
  std::copy_n(source.hasSamples,Resources::MAX_NUM_SKELETAL_NODES,hasSamples);
  std::copy_n(source.base,Resources::MAX_NUM_SKELETAL_NODES,base);
  std::copy_n(source.tr,Resources::MAX_NUM_SKELETAL_NODES,tr);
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
    fout.write(i.seq->name,start,uint32_t(i.bs),uint64_t(0)); // was the start of a blend
    }
  fout.write(lastUpdate);
  fout.write(combo.bits);
  fout.write(rotation ? rotation->name : "");
  fout.write(itemUseSt,itemUseDestSt);
  fout.write(headRotX,headRotY);

  for(auto& i:hasSamples)
    fout.write(uint8_t(i));
  for(auto& i:base)
    fout.write(i);
  for(auto& i:raw)
    fout.write(i);
  for(auto& i:tr)
    fout.write(i);
  }

void Pose::load(SaveArchive &fin, const AnimationSolver& solver) {
  clearRagdollPose();
  std::string name;
  uint8_t     sz = uint8_t(lay.size());

  fin.read(sz);
  lay.resize(sz);
  for(auto& i:lay) {
    fin.read(name,i.sAnim,reinterpret_cast<uint32_t&>(i.bs));
    i.sOrigin = i.sAnim;
    if(fin.version()>43) {
      uint64_t sBlend = 0;
      fin.read(sBlend);
      }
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
  for(auto& i:hasSamples)
    fin.read(reinterpret_cast<uint8_t&>(i));
  for(auto& i:base)
    fin.read(i);
  for(auto& i:raw)
    fin.read(i);
  for(auto& i:tr)
    fin.read(i);
  ++trRevision;
  blend.reset(numBones);
  }

void Pose::setFlags(Pose::Flags f) {
  flag         = f;
  needToUpdate = true;
  }

bool Pose::hasStateSlow(BodyState s) const {
  for(auto& i:lay)
    if(i.bs==s)
      return true;
  return false;
  }

void Pose::updateLayerCache() {
  uint32_t bs = BS_NONE;
  uint8_t  sfx = 0;
  uint8_t  stateMask = 0;
  bool     attack = false;
  bool     idle = true;
  bool     itemInHand = false;
  const Animation::Sequence* standBase = nullptr;
  bool     multiStandBase = false;
  for(const auto& i:lay) {
    const bool handItem = (i.bs==BS_ITEMINTERACT && i.seq->layer==21);
    if(handItem) {
      itemInHand = true;
      } else {
      bs = std::max(bs,uint32_t(i.bs&(BS_MAX | BS_FLAG_MASK)));
      if(standBase!=nullptr)
        multiStandBase = true;
      else
        standBase = i.seq;
      }
    if(i.seq!=nullptr && (i.seq->data!=nullptr || (useXsomaSidecars && i.seq->xsoma!=nullptr))) {
      const auto& d = seqData(i.seq);
      if(!d.sfx.empty() || !d.gfx.empty())
        ++sfx;
      }
    if(i.seq->isAttackAnim())
      attack = true;
    if(!i.seq->isIdle())
      idle = false;
    switch(i.bs) {
      case BS_MOBINTERACT: stateMask |= StateMobInteract; break;
      case BS_CLIMB:       stateMask |= StateClimb;       break;
      case BS_HIT:         stateMask |= StateHit;         break;
      case BS_PARADE:      stateMask |= StateParade;      break;
      default: break;
      }
    }
  cachedBodyState  = BodyState(bs);
  hasSfx           = sfx;
  cachedStateMask  = stateMask;
  cachedAttackAnim = attack;
  cachedIdle       = idle;
  cachedItemInHand = itemInHand;
  cachedStanding   = !multiStandBase && standBase!=nullptr &&
                     !isTransitionSeq(standBase) && standBase->standingAnim;
  }

bool Pose::hasStateFlag(BodyState f) const {
  for(auto& i:lay)
    if((i.bs & (BS_FLAG_MASK | BS_MOD_MASK))==f)
      return true;
  return false;
  }

bool Pose::isLoopSeq(const Animation::Sequence* seq) const {
  if(seq==nullptr)
    return false;
  return (useXsomaSidecars && seq->xsoma!=nullptr) ? seq->xsoma->loop : (seq->animCls==Animation::Loop);
  }

bool Pose::isTransitionSeq(const Animation::Sequence* seq) const {
  if(seq==nullptr)
    return false;
  return (useXsomaSidecars && seq->xsoma!=nullptr) ? !seq->xsoma->loop : (seq->animCls==Animation::Transition);
  }

void Pose::setUseXsomaSidecars(bool enable) {
  if(useXsomaSidecars==enable)
    return;
  useXsomaSidecars = enable;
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
  if(skeleton==nullptr || shadowTr==nullptr || count<numBones || numBones==0)
    return;
  std::copy_n(shadowTr,numBones,tr);
  ++trRevision;
  skeletonDirty = false;
  }

void Pose::setSkeleton(const Skeleton* sk) {
  if(skeleton==sk)
    return;
  clearRagdollPose();
  skeleton = sk;
  // another body: nothing is left of the last one's root on its curve
  rootNow   = rootShown = RootDriver();
  rootShift = rootCarry = Vec3();
  for(auto& i:tr)
    i.identity();
  ++trRevision;
  if(skeleton!=nullptr) {
    numBones = skeleton->tr.size();
    } else {
    numBones = 0;
    }
  for(auto& i:hasSamples)
    i = S_None;
  blend.reset(numBones);
  blend.setWeaponBody(skeleton!=nullptr && skeleton->findNode("ZS_RIGHTHAND")<skeleton->nodes.size());
  ik.setSkeleton(skeleton);
  gaze.setSkeleton(skeleton);
  lean.setSkeleton(skeleton);
  aim.setSkeleton(skeleton);
  walk.setSkeleton(skeleton);
  bowDraw.setSkeleton(skeleton);
  qhand.setSkeleton(skeleton);
  flinch.setSkeleton(skeleton);
  reach.setSkeleton(skeleton);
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

bool Pose::startAnim(const AnimationSolver& solver, const Animation::Sequence *sq, uint8_t comb, BodyState bs,
                     StartHint hint, uint64_t tickCount) {
  if(sq==nullptr)
    return false;
  // NOTE: zero stands for no-comb, other numbers are comb-index+1
  comb = std::min<uint8_t>(comb, uint8_t(sq->comb.size()));

  const bool force = (hint&Force);

  for(auto& i:lay)
    if(i.seq->layer==sq->layer) {
      const bool hasNext   = !i.seq->next.empty();
      const bool finished  = i.seq->isFinished(layerTime(i,tickCount),i.sAnim,combo.len(),useXsomaSidecars) && !hasNext && !isLoopSeq(i.seq);
      const bool interrupt = force || i.seq->canInterrupt(layerTime(i,tickCount),i.sAnim,combo.len(),useXsomaSidecars);
      if(i.seq==sq && i.comb==comb && !finished) {
        const bool changed=i.bs!=bs;
        i.bs = bs;
        if(changed) {
          updateLayerCache();
          recordLogicalInput(LogicalInput::Kind::LayerSet,&i,tickCount);
          }
        return true;
        }
      if(!interrupt && !finished)
        return false;
      if(i.bs==BS_ITEMINTERACT) {
        stopItemStateAnim(solver,tickCount);
        return false;
        }
      //WA: Emulate behaviour of vanilla: lurker skips transition animations when entering the water
      const bool swimFix = (i.sAnim==tickCount && i.bs==BS_SWIM && bs==BS_SWIM);
      const Animation::Sequence* tr=nullptr;
      if(i.seq->shortName!=nullptr && sq->shortName!=nullptr && !swimFix) {
        tr = footTransition(solver,i,*sq,tickCount);
        if(tr==nullptr) {
          string_frm tansition("T_",i.seq->shortName,"_2_",sq->shortName);
          tr = solver.solveFrm(tansition);
          }
        }
      if(tr==nullptr && sq->shortName!=nullptr && i.bs==BS_STAND) {
        string_frm tansition("T_STAND_2_",sq->shortName);
        tr = solver.solveFrm(tansition);
        }
      if(tr==nullptr && i.seq->shortName!=nullptr && bs==BS_STAND) {
        string_frm tansition("T_",i.seq->shortName,"_2_STAND");
        tr = solver.solveFrm(tansition);
        bs = tr ? i.bs : bs;
        }
      onRemoveLayer(i,LogicalInput::Cause::Explicit,tickCount);
      i.seq      = tr ? tr : sq;
      i.sAnim    = tickCount;
      i.sOrigin  = tickCount;
      i.comb     = comb;
      i.bs       = bs;
      onAddLayer(i,LogicalInput::Cause::Explicit,tickCount);
      updateLayerCache();
      return true;
      }
  addLayer(sq,bs,comb,tickCount);
  return true;
  }

const Animation::Sequence* Pose::footTransition(const AnimationSolver& solver, const Layer& l,
                                                const Animation::Sequence& to, uint64_t tickCount) const {
  // out of a moving loop that is nearer to its half than to its start: the transition from the right foot, if any
  auto& from = *l.seq;
  if(!StopFoot::enabled() || !isLoopSeq(&from) || (from.data==nullptr && !(useXsomaSidecars && from.xsoma!=nullptr)) || from.reverse)
    return nullptr;
  const auto&    fd     = seqData(&from);
  const uint32_t frames = fd.loopFrames();
  if(frames==fd.numFrames)
    return nullptr; // stands in place
  const uint64_t now = layerTime(l,tickCount);
  if(now<l.sAnim || !StopFoot::isRight(StopFoot::phase(now-l.sAnim,fd.fpsRate,frames)))
    return nullptr;
  const std::string right = StopFoot::rightName(from.shortName);
  if(right.empty())
    return nullptr;
  string_frm tansition("T_",right,"_2_",to.shortName);
  auto ret = solver.solveFrm(tansition);
  if(ret!=nullptr && !ret->isSettle())
    ret = nullptr; // the base's only right clip, T_WALKR_2_WALK, was cut for an older walk loop: see stopfoot.h
  static const bool log = std::getenv("OPENGOTHIC_STOPFOOT_LOG")!=nullptr;
  if(log)
    Log::i("stopfoot: ",from.name," -> ",to.name,": ",ret ? ret->name.c_str() : "no right transition");
  return ret;
  }

bool Pose::stopAnim(std::string_view name, bool atEase) {
  bool done=false;
  size_t ret=0;
  for(size_t i=0;i<lay.size();++i) {
    bool rm = (name.empty() || lay[i].seq->name==name);
    if(itemUseSt!=0 && lay[i].bs==BS_ITEMINTERACT)
      rm = false;

    if(!rm) {
      if(ret!=i)
        lay[ret] = lay[i];
      ret++;
      } else {
      if(atEase)
        blend.easeOut(lay[i].seq);
      onRemoveLayer(lay[i]);
      done=true;
      }
    }
  lay.resize(ret);
  if(done)
    updateLayerCache();
  return done;
  }

bool Pose::stopWalkAnim() {
  bool done=false;
  size_t ret=0;
  for(size_t i=0;i<lay.size();++i) {
    if(lay[i].bs!=BS_RUN && lay[i].bs!=BS_SPRINT && lay[i].bs!=BS_SNEAK && lay[i].bs!=BS_WALK) {
      if(ret!=i)
        lay[ret] = lay[i];
      ret++;
      } else {
      onRemoveLayer(lay[i]);
      done=true;
      }
    }
  lay.resize(ret);
  if(done)
    updateLayerCache();
  return done;
  }

void Pose::interrupt() {
  size_t ret=0;
  for(size_t i=0;i<lay.size();++i) {
    if(BS_FLAG_INTERRUPTABLE & lay[i].bs) {
      onRemoveLayer(lay[i]);
      } else {
      if(ret!=i)
        lay[ret] = lay[i];
      ret++;
      }
    }
  if(ret!=lay.size()) {
    lay.resize(ret);
    updateLayerCache();
    }
  }

void Pose::stopAllAnim() {
  if(lay.empty())
    return;
  for(auto& i:lay)
    onRemoveLayer(i);
  lay.clear();
  updateLayerCache();
  }

void Pose::processLayers(AnimationSolver& solver, uint64_t tickCount) {
  if(hasTransitions==0)
    return;

  size_t ret    = 0;
  bool   doSort = false;
  for(size_t i=0; i<lay.size(); ++i) {
    auto& l = lay[i];
    if(isTransitionSeq(l.seq) && l.seq->isFinished(layerTime(l,tickCount),l.sAnim,combo.len(),useXsomaSidecars)) {
      auto next = solveNext(solver,l);
      if(next!=l.seq) {
        needToUpdate = true;
        onRemoveLayer(l,LogicalInput::Cause::Natural,tickCount);

        if(next!=nullptr) {
          if(l.seq==rotation)
            rotation = next;
          doSort  = l.seq->layer!=next->layer;
          auto bs = (l.bs & BS_MAX);
          // WA for:
          // 1. for swampshark, "T_STUMBLEB" has next animationn: "S_FISTRUN"
          // 2. for some of jump-back animnations, also 'next' is not empty
          if(bs==BS_STUMBLE || bs==BS_PARADE)
            l.bs = BS_NONE;
          l.seq   = next;
          l.sAnim = tickCount;
          l.sOrigin = tickCount;
          onAddLayer(l,LogicalInput::Cause::Natural,tickCount);
          ret++;
          }
        continue;
        }
      }
    if(ret!=i)
      lay[ret] = lay[i];
    ret++;
    }
  lay.resize(ret);

  if(doSort) {
    std::sort(lay.begin(),lay.end(),[](const Layer& a,const Layer& b){
      return a.seq->layer<b.seq->layer;
      });
    }
  updateLayerCache();
  }

void Pose::flushSkeleton() {
  if(!skeletonDirty)
    return;
  skeletonDirty = false;
  mkSkeleton(pos);
  }

void Pose::endSkeletonBatch() {
  deferSkeleton = false;
  if(!skeletonDirty)
    return;
  skeletonDirty = false;
  mkSkeleton(pos);
  }

bool Pose::update(uint64_t tickCount, bool force) {
  if(stopUntil!=0 && tickCount>=stopUntil)
    endHitStop();
  if(lay.size()==0) {
    const bool ret = needToUpdate || !physical.empty() || physicalReturning;
    const bool make = ret || skeletonDirty || lastUpdate==0;
    if(physicalReturning)
      lastUpdate = tickCount;
    if(make) {
      if(deferSkeleton && physical.empty() && !physicalReturning) {
        skeletonDirty = true;
        } else {
        skeletonDirty = false;
        mkSkeleton(pos);
        }
      }
    needToUpdate = false;
    pendingLayerPose = false;
    blendingLayerPose = false;
    lastUpdate   = tickCount;
    return ret;
    }

  bool needMkSkeleton = false;
  if(lastUpdate!=tickCount || force) {
    bool hasDynamicFrame = false;
    rootNow = RootDriver();
    const bool singleLayer = lay.size()==1 && !physicalReturning;
    if(!singleLayer)
      blend.clearSteadySingleLayer();
    const Animation::Sequence* singleSeq    = nullptr;
    uint64_t                   singleOrigin = 0;
    bool                       singleSampled = false;
    for(auto& i:lay) {
      const Animation::Sequence* seq = i.seq;
      if(0<i.comb && i.comb<=i.seq->comb.size()) {
        if(auto sx = i.seq->comb[size_t(i.comb-1)])
          seq = sx;
        }

      auto&        d         = seqData(seq);
      const size_t numFrames = d.numFrames;
      if(numFrames==1 && !needToUpdate)
        continue; //mobsi

      const bool isXsoma = useXsomaSidecars && seq->xsoma!=nullptr;
      const bool skipBlendDrive = singleLayer && !isXsoma && blend.isSteadySingleLayer(seq,i.sOrigin,tickCount);
      const bool frameChanged = updateFrame(*seq,i.bs,i.sAnim,i.sOrigin,layerTime(i,tickCount),skipBlendDrive);
      needMkSkeleton |= frameChanged;
      if(numFrames>1 && frameChanged)
        hasDynamicFrame = true;
      if(singleLayer && frameChanged && !isXsoma) {
        singleSeq     = seq;
        singleOrigin  = i.sOrigin;
        singleSampled = true;
        }
      }
    const bool rootChanged = settleRootShift(tickCount);
    needMkSkeleton |= rootChanged;
    // The physical return already owns the transition from the shown pose. A second ordinary
    // offset underneath it would change its target, and is not part of the legacy pose save.
    blendingLayerPose = false;
    if(physicalReturning)
      std::copy_n(raw,numBones,base);
    else
      blendingLayerPose = blend.apply(raw,base,numBones,tickCount);
    if(singleSampled && !blendingLayerPose)
      blend.markSteadySingleLayer(singleSeq,singleOrigin);
    needMkSkeleton |= blendingLayerPose;
    const bool haltChanged = applyHalt(tickCount);
    needMkSkeleton |= haltChanged;
    lastUpdate   = tickCount;
    needToUpdate = hasDynamicFrame || rootChanged || blendingLayerPose || haltChanged;
    pendingLayerPose = false;
    }

  if(needMkSkeleton || skeletonDirty || force || !physical.empty() || physicalReturning) {
    if(deferSkeleton && physical.empty() && !physicalReturning) {
      skeletonDirty = true;
      return true;
      }
    skeletonDirty = false;
    mkSkeleton(pos);
    return true;
    }
  return false;
  }

bool Pose::updateFrame(const Animation::Sequence &s, BodyState bs, uint64_t sTime, uint64_t sOrigin, uint64_t now,
                       bool skipBlendDrive) {
  if(useXsomaSidecars && s.xsoma!=nullptr) {
    const auto& d = s.xsoma->timing;
    if(d.numFrames==0)
      return false;
    if(s.xsoma->layerMask==Animation::XsomaClipData::LayerMask::FullBody && s.layer<=1) {
      const uint64_t localMs = now-sTime;
      const bool     loop    = s.xsoma->loop;
      const auto     k       = AnimSample::keys(localMs,d.fpsRate,loop ? d.loopFrames() : d.numFrames,loop,s.reverse);
      rootNow.seq    = &s;
      rootNow.origin = sOrigin;
      rootNow.shift  = Vec3();
      if(d.sparse && AnimSample::enabled() && !d.tr.empty()) {
        auto key = [&](size_t frame, int cycles) {
          const auto p = frame<d.tr.size() ? d.tr[frame] : d.moveTr;
          return asset::Vec3(d.translate.x+p.x+d.moveTr.x*float(cycles),
                             d.translate.y+p.y,
                             d.translate.z+p.z+d.moveTr.z*float(cycles));
          };
        const auto p0 = key(k.before,k.cycBefore), p3 = key(k.after,k.cycAfter);
        const auto off = AnimSample::offLine(k.hasBefore ? &p0 : nullptr,key(k.a,0),key(k.b,k.cycB),
                                             k.hasAfter ? &p3 : nullptr,k.t);
        rootNow.shift = Vec3(off.x,0,off.z);
        }
      }
    return true;
    }
  auto&        d         = *s.data;
  const size_t idSize    = d.nodeIndex.size();
  const size_t numFrames = d.numFrames;
  if(numFrames==0 || idSize==0 || d.samples.size()%idSize!=0)
    return false; // error

  now = now-sTime;

  // a loop that carries the body ends on its next cycle's first frame: that frame is not played twice
  const bool  loop    = s.animCls==Animation::Loop;
  const float fpsRate = d.fpsRate;
  const auto  k       = AnimSample::keys(now,fpsRate,loop ? d.loopFrames() : numFrames,loop,s.reverse);
  // a clip with fewer keys than its source goes on a curve through them (animsample.h), the others on a line
  const bool  smooth  = d.sparse && AnimSample::enabled();

  auto* sampleA = &d.samples[k.a*idSize];
  auto* sampleB = &d.samples[k.b*idSize];
  auto* before  = smooth && k.hasBefore ? &d.samples[k.before*idSize] : nullptr;
  auto* after   = smooth && k.hasAfter  ? &d.samples[k.after *idSize] : nullptr;

  const size_t root = (skeleton!=nullptr && !skeleton->rootNodes.empty()) ? skeleton->rootNodes[0] : 0;
  const auto   w    = smooth ? AnimSample::Weights::make(k.t) : AnimSample::Weights{};

  auto applyRoot = [&](size_t i, size_t idx, asset::AnimationSample& smp) {
    if(i==0) {
      if(bs==BS_CLIMB || bs==BS_SWIM || bs==BS_DIVE || bs==BS_JUMP)
        smp.position.y = trY;
      }
    if(idx==root) {
      rootNow.seq    = &s;
      rootNow.origin = sOrigin;
      rootNow.shift  = Vec3();
      if(s.reloadAnim && i==0) {
        const float sway = 1.f-walk.blendWeight();
        rootNow.shift = Vec3((smp.position.x-d.translate.x)*sway,0,(smp.position.z-d.translate.z)*sway);
        }
      else if(smooth && i==0) {
        // The body travels along the straight line between the root's keys (Animation::Sequence::translateXZ),
        // the legs are on the curve: the root of the pose is as far off the body as its curve is off that line,
        // or a planted foot would slide by it. A loop's keys of the next cycle are one travel further on
        auto key = [&](size_t frame, int cycles) {
          auto p = d.samples[frame*idSize].position;
          p.x += d.moveTr.x*float(cycles);
          p.z += d.moveTr.z*float(cycles);
          return p;
          };
        const auto pb = key(k.b,k.cycB);
        const auto p0 = key(k.before,k.cycBefore), p3 = key(k.after,k.cycAfter);
        const auto off = AnimSample::offLine(k.hasBefore ? &p0 : nullptr,sampleA[0].position,pb,
                                             k.hasAfter ? &p3 : nullptr,k.t);
        rootNow.shift = Vec3(off.x,0,off.z);
        }
      }
    };

  // Process bone 0 once (handles BS_* trY override and i==0 root shift).
  {
    const size_t idx0 = d.nodeIndex[0];
    if(idx0 < numBones) {
      auto smp = smooth ? AnimSample::mixWeighted(before,sampleA[0],sampleB[0],after,w)
                        : mix(sampleA[0],sampleB[0],k.t);
      applyRoot(0, idx0, smp);
      hasSamples[idx0] = S_Valid;
      raw       [idx0] = smp;
      if(!skipBlendDrive)
        blend.drive(idx0,s,sOrigin,sampleA[0],sampleB[0],fpsRate,before,after,k.t,smooth);
      }
  }

  const auto* nodeIdx = d.nodeIndex.data();
  auto storeTail = [&](auto&& sampleAt) {
    if(skipBlendDrive) {
      for(size_t i=1; i<idSize; ++i) {
        const size_t idx = nodeIdx[i];
        if(idx>=numBones)
          continue;
        auto smp = sampleAt(i);
        if(idx==root) {
          rootNow.seq    = &s;
          rootNow.origin = sOrigin;
          rootNow.shift  = Vec3();
          }
        hasSamples[idx] = S_Valid;
        raw       [idx] = smp;
        }
      } else {
      for(size_t i=1; i<idSize; ++i) {
        const size_t idx = nodeIdx[i];
        if(idx>=numBones)
          continue;
        auto smp = sampleAt(i);
        if(idx==root) {
          rootNow.seq    = &s;
          rootNow.origin = sOrigin;
          rootNow.shift  = Vec3();
          }
        hasSamples[idx] = S_Valid;
        raw       [idx] = smp;
        blend.drive(idx,s,sOrigin,sampleA[i],sampleB[i],fpsRate,
                    before!=nullptr ? before+i : nullptr,after!=nullptr ? after+i : nullptr,k.t,smooth);
        }
      }
    };

  if(smooth) {
    if(w.isZero) {
      storeTail([&](size_t i) {
        asset::AnimationSample r;
        r.position = sampleA[i].position;
        const auto& q = sampleA[i].rotation;
        r.rotation = AnimSample::detail::normalizeQuat(q.w,q.x,q.y,q.z,q);
        return r;
        });
      } else if(before!=nullptr && after!=nullptr) {
      storeTail([&](size_t i) {
        return AnimSample::mixWeightedNonZero<true,true>(before+i,sampleA[i],sampleB[i],after+i,w);
        });
      } else if(before!=nullptr) {
      storeTail([&](size_t i) {
        return AnimSample::mixWeightedNonZero<true,false>(before+i,sampleA[i],sampleB[i],nullptr,w);
        });
      } else if(after!=nullptr) {
      storeTail([&](size_t i) {
        return AnimSample::mixWeightedNonZero<false,true>(nullptr,sampleA[i],sampleB[i],after+i,w);
        });
      } else {
      storeTail([&](size_t i) {
        return AnimSample::mixWeightedNonZero<false,false>(nullptr,sampleA[i],sampleB[i],nullptr,w);
        });
      }
    } else if(k.t==0.f) {
    storeTail([&](size_t i) { return sampleA[i]; });
    } else {
    const float t = k.t;
    storeTail([&](size_t i) { return mix(sampleA[i],sampleB[i],t); });
    }
  return true;
  }

bool Pose::settleRootShift(uint64_t now) {
  if(rootNow.seq==nullptr)
    return false; // nothing sampled the root this frame: what is shown stays
  if(rootNow.seq!=rootShown.seq || rootNow.origin!=rootShown.origin) {
    // another animation has the root: the shift shown goes over to the new one's without a jump
    rootCarry      = rootShift-rootNow.shift;
    rootCarryStart = now;
    }
  rootShown = rootNow;
  Vec3 shift = rootNow.shift;
  if(rootCarry!=Vec3()) {
    static const float CarryTime = 150.f; // ms: AnimBlend's shortest switch
    const float t = now>rootCarryStart ? float(now-rootCarryStart)/CarryTime : 0.f;
    if(t>=1.f)
      rootCarry = Vec3(); else
      shift += rootCarry*(1.f-t*t*(3.f-2.f*t));
    }
  const bool changed = shift!=rootShift;
  rootShift = shift;
  return changed;
  }

void Pose::mkSkeleton(const Tempest::Matrix4x4& mt) {
  mkSkeleton(mt,mt.at(3,1));
  }

void Pose::mkSkeleton(const Tempest::Matrix4x4& mt, float ikFloorY) {
  if(skeleton==nullptr)
    return;
  ++trRevision;
  Matrix4x4 m = mt;
  m.translate(mkBaseTranslation());
  if(skeleton->ordered)
    implMkSkeleton(m); else
    implMkSkeleton(m,size_t(-1));
  if(walk.needsApply())
    walk.apply(tr,numBones,base,m);
  if(lean.hasOffset())
    lean.apply(tr,numBones,Vec3(mt.at(3,0),mt.at(3,1),mt.at(3,2)));
  if(ik.isValid())
    ik.apply(tr,numBones,ikFloorY,aim.pelvisOffset(),&walk);
  if(walk.needsApply())
    walk.captureFeet(tr,numBones);
  if(bowDraw.needsHold())
    bowDraw.hold(tr,numBones,mt);
  if(aim.needsApply())
    aim.apply(tr,numBones,Vec3(mt.at(3,0),mt.at(3,1),mt.at(3,2)),
              Vec3(mt.at(2,0),0,mt.at(2,2)));
  if(bowDraw.needsApply())
    bowDraw.apply(tr,numBones);
  if(qhand.weight()>0.f)
    qhand.apply(tr,numBones);
  if(!gaze.isIdle())
    gaze.apply(tr,numBones);
  if(flinch.isActive())
    flinch.apply(tr,numBones);
  if(reach.needsApply())
    reach.apply(tr,numBones);
  if(!physical.empty())
    applyRagdollPose();
  else if(physicalReturning)
    applyRagdollReturn();
  if(aim.needsFinish())
    aim.finish(tr,numBones,Vec3(mt.at(3,0),mt.at(3,1),mt.at(3,2)),
               Vec3(mt.at(2,0),0,mt.at(2,2)),bowDraw.seenOnly());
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
  physical = worldBones;
  physicalMask.assign(numBones,0);
  for(const auto i:physicalBones)
    physicalMask[i] = 1;
  physicalWeight = std::min(weight,1.f);
  physicalReturning = false;
  physicalRaw.clear();
  physicalShown.clear();
  physicalTargetNext.clear();
  physicalStretchFrom.clear();
  physicalStretchTarget.clear();
  needToUpdate = true;
  return true;
  }

void Pose::clearRagdollPose(bool blendFromPhysical, uint64_t tickCount) {
  if(blendFromPhysical && !physical.empty() && skeleton!=nullptr && numBones>0) {
    physicalShown.resize(numBones);
    physicalRaw.resize(numBones);
    physicalStretchFrom.resize(numBones);
    physicalStretchTarget.resize(numBones);
    for(size_t i=0; i<numBones; ++i) {
      const auto parent = skeleton->nodes[i].parent;
      Matrix4x4 inv = parent<numBones ? tr[parent] : pos;
      inv.inverse();
      const auto local=inv*tr[i];
      physicalShown[i] = physicalSample(local);
      physicalStretchFrom[i] = physicalStretch(local,physicalShown[i]);
      }
    physicalBlend.reset(numBones);
    std::vector<asset::AnimationSample> previous;
    uint64_t previousTime=0;
    if(physicalPreviousWorld.size()==numBones && physicalCurrentTime>physicalPreviousTime &&
       physicalCurrentTime-physicalPreviousTime<=250 && tickCount>=physicalCurrentTime-physicalPreviousTime) {
      previous.resize(numBones);
      for(size_t i=0;i<numBones;++i) {
        const auto parent=skeleton->nodes[i].parent;
        // Both root samples use the new object frame: rebasing the NPC must not inject velocity.
        Matrix4x4 inv=parent<numBones ? physicalPreviousWorld[parent] : pos;
        inv.inverse();
        previous[i]=physicalSample(inv*physicalPreviousWorld[i]);
        }
      previousTime=tickCount-(physicalCurrentTime-physicalPreviousTime);
      }
    physicalBlend.transitionFrom(physicalShown.data(),numBones,tickCount,
                                 previous.empty() ? nullptr : previous.data(),previousTime);
    blend.reset(numBones);
    physicalReturning = true;
    } else {
    physicalBlend.reset(0);
    physicalReturning = false;
    physicalRaw.clear();
    physicalShown.clear();
    physicalTargetNext.clear();
    physicalStretchFrom.clear();
    physicalStretchTarget.clear();
    }
  physical.clear();
  physicalMask.clear();
  physicalPreviousWorld.clear();
  physicalCurrentWorld.clear();
  physicalPreviousTime=0;
  physicalCurrentTime=0;
  needToUpdate = true;
  }

void Pose::saveRagdollRecovery(SaveArchive& fout) const {
  fout.write(physicalReturning);
  if(!physicalReturning)
    return;
  fout.write(uint16_t(3),skeleton->name(),uint32_t(numBones));
  for(const auto& i:physicalShown)
    fout.write(i);
  for(const auto& i:physicalStretchFrom)
    fout.write(i);
  physicalBlend.saveExternal(fout);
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
  physicalShown.resize(count);
  physicalRaw.resize(count);
  physicalStretchFrom.resize(count);
  physicalStretchTarget.resize(count);
  for(auto& i:physicalShown) {
    fin.read(i);
    if(!validPhysicalFrame(mkMatrix(i)))
      throw std::runtime_error("Invalid ragdoll return pose");
    }
  for(auto& m:physicalStretchFrom) {
    fin.read(m);
    if(!validStretch(m))
      throw std::runtime_error("Invalid ragdoll return stretch");
    }
  physicalBlend.loadExternal(fin,numBones,version>=3);
  blend.reset(numBones);
  physicalReturning = true;
  needToUpdate = true;
  }

void Pose::applyRagdollPose() {
  // Recover finished local relations before adding the large world translation. World-space
  // parent/child matrices have already rounded their attachment positions by that point: even a
  // double inverse cannot recover them. Replay the same procedural state on a private pose at the
  // origin, retaining the object's complete basis and the IK's original absolute ground offset.
  Pose local(*this,OriginReplayTag{});
  auto object=pos;
  object.set(3,0,0.f);
  object.set(3,1,0.f);
  object.set(3,2,0.f);
  local.mkSkeleton(object,pos.at(3,1));
  bool done[Resources::MAX_NUM_SKELETAL_NODES] = {};
  for(size_t i=0; i<numBones; ++i)
    applyRagdollPose(i,local.tr,done);
  if(physicalCurrentWorld.size()==numBones && lastUpdate>physicalCurrentTime) {
    physicalPreviousWorld=physicalCurrentWorld;
    physicalPreviousTime=physicalCurrentTime;
    }
  physicalCurrentWorld.assign(tr,tr+numBones);
  physicalCurrentTime=lastUpdate;
  }

void Pose::applyRagdollPose(size_t i, const Matrix4x4* animated, bool* done) {
  if(done[i])
    return;
  const size_t parent = skeleton->nodes[i].parent;
  if(parent<numBones)
    applyRagdollPose(parent,animated,done);
  if(physicalMask[i]) {
    tr[i] = physicalWeight>=1.f ? physical[i] : IkMath::blend(tr[i],physical[i],physicalWeight);
    } else if(parent<numBones) {
    tr[i] = tr[parent]*relativeAffine(animated[parent],animated[i]);
    }
  done[i] = true;
  }

void Pose::applyRagdollReturn() {
  Matrix4x4 animated[Resources::MAX_NUM_SKELETAL_NODES];
  std::copy_n(tr,numBones,animated);
  for(size_t i=0; i<numBones; ++i) {
    const auto parent = skeleton->nodes[i].parent;
    Matrix4x4 inv = parent<numBones ? tr[parent] : pos;
    inv.inverse();
    const auto local=inv*tr[i];
    physicalRaw[i] = physicalSample(local);
    physicalStretchTarget[i] = physicalStretch(local,physicalRaw[i]);
    }
  if(physicalBlend.hasExternalSeed()) {
    // Sample the same finished animation slightly ahead on a private value copy. This includes
    // root-motion cancellation and post-passes without advancing game state or firing events.
    Pose future=*this;
    future.deferSkeleton = false;
    future.clearRagdollPose();
    future.blend.reset(numBones);
    future.update(lastUpdate+1,true);
    physicalTargetNext.resize(numBones);
    for(size_t i=0;i<numBones;++i) {
      const auto parent=skeleton->nodes[i].parent;
      Matrix4x4 inv=parent<numBones ? future.tr[parent] : future.pos;
      inv.inverse();
      physicalTargetNext[i]=physicalSample(inv*future.tr[i]);
      }
    physicalBlend.setExternalTarget(physicalRaw.data(),physicalTargetNext.data(),numBones,1000.f);
    }
  physicalReturning = physicalBlend.apply(physicalRaw.data(),physicalShown.data(),numBones,lastUpdate);
  const float affineWeight=physicalBlend.externalWeight(lastUpdate);
  bool done[Resources::MAX_NUM_SKELETAL_NODES] = {};
  auto bone = [&](auto&& self, size_t i) -> void {
    if(done[i])
      return;
    const auto parent = skeleton->nodes[i].parent;
    if(parent<numBones)
      self(self,parent);
    auto stretch=Matrix4x4::mkIdentity();
    for(int c=0;c<3;++c)
      for(int r=0;r<3;++r)
        stretch.set(c,r,physicalStretchTarget[i].at(c,r)*(1.f-affineWeight)+physicalStretchFrom[i].at(c,r)*affineWeight);
    tr[i] = (parent<numBones ? tr[parent] : pos)*(mkMatrix(physicalShown[i])*stretch);
    done[i] = true;
    };
  if(physicalReturning)
    for(size_t i=0; i<numBones; ++i)
      bone(bone,i);
  if(physicalReturning) {
    bool finite=true;
    for(size_t b=0;b<numBones;++b)
      for(size_t i=0;i<16;++i)
        finite &= std::isfinite(tr[b].data()[i]);
    if(!finite) {
      // Individually finite affine locals in a damaged archive can still overflow their hierarchy.
      // Restore the whole finished animation transactionally before any bone reaches rendering.
      std::copy_n(animated,numBones,tr);
      physicalReturning=false;
      }
    }
  if(!physicalReturning) {
    // Record the current animation as the ordinary driver's starting point, so a later switch
    // gets its usual transition without resurrecting an offset from before the body fell.
    blend.apply(raw,base,numBones,lastUpdate);
    physicalBlend.reset(0);
    physicalRaw.clear();
    physicalShown.clear();
    physicalTargetNext.clear();
    physicalStretchFrom.clear();
    physicalStretchTarget.clear();
    }
  }

static bool isAffineMat(const Matrix4x4& m) {
  const float* d = m.data();
  return d[3]==0.f && d[7]==0.f && d[11]==0.f && d[15]==1.f;
  }

static inline void mulAffineDirect(Matrix4x4& dst, const Matrix4x4& a, const Matrix4x4& b) {
  const float* ap = a.data();
  const float* bp = b.data();
#if defined(__SSE2__)
  const __m128 a0 = _mm_loadu_ps(ap + 0);
  const __m128 a1 = _mm_loadu_ps(ap + 4);
  const __m128 a2 = _mm_loadu_ps(ap + 8);
  const __m128 a3 = _mm_loadu_ps(ap + 12);
  const __m128 maskXYZ = _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1));
  auto mulCol = [&](float b0, float b1, float b2) -> __m128 {
    __m128 r = _mm_add_ps(_mm_mul_ps(a0, _mm_set1_ps(b0)), _mm_mul_ps(a1, _mm_set1_ps(b1)));
    r = _mm_add_ps(r, _mm_mul_ps(a2, _mm_set1_ps(b2)));
    return _mm_and_ps(r, maskXYZ);
    };
  const __m128 c0 = mulCol(bp[0],  bp[1],  bp[2]);
  const __m128 c1 = mulCol(bp[4],  bp[5],  bp[6]);
  const __m128 c2 = mulCol(bp[8],  bp[9],  bp[10]);
  const __m128 c3 = _mm_add_ps(mulCol(bp[12], bp[13], bp[14]), a3);
  _mm_storeu_ps(dst[0], c0);
  _mm_storeu_ps(dst[1], c1);
  _mm_storeu_ps(dst[2], c2);
  _mm_storeu_ps(dst[3], c3);
#elif defined(__ARM_NEON)
  const float32x4_t a0 = vld1q_f32(ap + 0);
  const float32x4_t a1 = vld1q_f32(ap + 4);
  const float32x4_t a2 = vld1q_f32(ap + 8);
  const float32x4_t a3 = vld1q_f32(ap + 12);
  const uint32x4_t  maskXYZ = {0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0u};
  auto mulCol = [&](float b0, float b1, float b2) -> float32x4_t {
    float32x4_t r = vaddq_f32(vmulq_f32(a0, vdupq_n_f32(b0)), vmulq_f32(a1, vdupq_n_f32(b1)));
    r = vaddq_f32(r, vmulq_f32(a2, vdupq_n_f32(b2)));
    return vreinterpretq_f32_u32(vandq_u32(vreinterpretq_u32_f32(r), maskXYZ));
    };
  const float32x4_t c0 = mulCol(bp[0],  bp[1],  bp[2]);
  const float32x4_t c1 = mulCol(bp[4],  bp[5],  bp[6]);
  const float32x4_t c2 = mulCol(bp[8],  bp[9],  bp[10]);
  const float32x4_t c3 = vaddq_f32(mulCol(bp[12], bp[13], bp[14]), a3);
  vst1q_f32(dst[0], c0);
  vst1q_f32(dst[1], c1);
  vst1q_f32(dst[2], c2);
  vst1q_f32(dst[3], c3);
#else
  for(size_t col=0; col<3; ++col) {
    float* out = dst[col];
    const float b0 = bp[col*4+0], b1 = bp[col*4+1], b2 = bp[col*4+2];
    out[0] = (ap[0]*b0 + ap[4]*b1) + ap[8]*b2;
    out[1] = (ap[1]*b0 + ap[5]*b1) + ap[9]*b2;
    out[2] = (ap[2]*b0 + ap[6]*b1) + ap[10]*b2;
    out[3] = 0.f;
    }
  float* out3 = dst[3];
  const float bx = bp[12], by = bp[13], bz = bp[14];
  out3[0] = ((ap[0]*bx + ap[4]*by) + ap[8]*bz)  + ap[12];
  out3[1] = ((ap[1]*bx + ap[5]*by) + ap[9]*bz)  + ap[13];
  out3[2] = ((ap[2]*bx + ap[6]*by) + ap[10]*bz) + ap[14];
  out3[3] = 1.f;
#endif
  }

static inline void mulSampleDirect(Matrix4x4& dst, const Matrix4x4& parent, const asset::AnimationSample& s) {
  const float x  = s.rotation.x, y = s.rotation.y, z = s.rotation.z, w = s.rotation.w;
  const float xx = x*x, yy = y*y, zz = z*z, ww = w*w;
  const float xy = x*y, xz = x*z, yz = y*z;
  const float wx = w*x, wy = w*y, wz = w*z;

  const float b00 = ww + xx - yy - zz;
  const float b01 = 2.0f * (xy - wz);
  const float b02 = 2.0f * (xz + wy);
  const float b10 = 2.0f * (xy + wz);
  const float b11 = ww - xx + yy - zz;
  const float b12 = 2.0f * (yz - wx);
  const float b20 = 2.0f * (xz - wy);
  const float b21 = 2.0f * (yz + wx);
  const float b22 = ww - xx - yy + zz;
  const float bx  = s.position.x;
  const float by  = s.position.y;
  const float bz  = s.position.z;

  const float* ap = parent.data();
#if defined(__SSE2__)
  const __m128 a0 = _mm_loadu_ps(ap + 0);
  const __m128 a1 = _mm_loadu_ps(ap + 4);
  const __m128 a2 = _mm_loadu_ps(ap + 8);
  const __m128 a3 = _mm_loadu_ps(ap + 12);
  const __m128 maskXYZ = _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1));
  auto mulCol = [&](float b0, float b1, float b2) -> __m128 {
    __m128 r = _mm_add_ps(_mm_mul_ps(a0, _mm_set1_ps(b0)), _mm_mul_ps(a1, _mm_set1_ps(b1)));
    r = _mm_add_ps(r, _mm_mul_ps(a2, _mm_set1_ps(b2)));
    return _mm_and_ps(r, maskXYZ);
    };
  _mm_storeu_ps(dst[0], mulCol(b00, b01, b02));
  _mm_storeu_ps(dst[1], mulCol(b10, b11, b12));
  _mm_storeu_ps(dst[2], mulCol(b20, b21, b22));
  _mm_storeu_ps(dst[3], _mm_add_ps(mulCol(bx, by, bz), a3));
#elif defined(__ARM_NEON)
  const float32x4_t a0 = vld1q_f32(ap + 0);
  const float32x4_t a1 = vld1q_f32(ap + 4);
  const float32x4_t a2 = vld1q_f32(ap + 8);
  const float32x4_t a3 = vld1q_f32(ap + 12);
  const uint32x4_t  maskXYZ = {0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0u};
  auto mulCol = [&](float b0, float b1, float b2) -> float32x4_t {
    float32x4_t r = vaddq_f32(vmulq_f32(a0, vdupq_n_f32(b0)), vmulq_f32(a1, vdupq_n_f32(b1)));
    r = vaddq_f32(r, vmulq_f32(a2, vdupq_n_f32(b2)));
    return vreinterpretq_f32_u32(vandq_u32(vreinterpretq_u32_f32(r), maskXYZ));
    };
  vst1q_f32(dst[0], mulCol(b00, b01, b02));
  vst1q_f32(dst[1], mulCol(b10, b11, b12));
  vst1q_f32(dst[2], mulCol(b20, b21, b22));
  vst1q_f32(dst[3], vaddq_f32(mulCol(bx, by, bz), a3));
#else
  float* c0 = dst[0];
  c0[0] = (ap[0]*b00 + ap[4]*b01) + ap[8]*b02;
  c0[1] = (ap[1]*b00 + ap[5]*b01) + ap[9]*b02;
  c0[2] = (ap[2]*b00 + ap[6]*b01) + ap[10]*b02;
  c0[3] = 0.f;
  float* c1 = dst[1];
  c1[0] = (ap[0]*b10 + ap[4]*b11) + ap[8]*b12;
  c1[1] = (ap[1]*b10 + ap[5]*b11) + ap[9]*b12;
  c1[2] = (ap[2]*b10 + ap[6]*b11) + ap[10]*b12;
  c1[3] = 0.f;
  float* c2 = dst[2];
  c2[0] = (ap[0]*b20 + ap[4]*b21) + ap[8]*b22;
  c2[1] = (ap[1]*b20 + ap[5]*b21) + ap[9]*b22;
  c2[2] = (ap[2]*b20 + ap[6]*b21) + ap[10]*b22;
  c2[3] = 0.f;
  float* c3 = dst[3];
  c3[0] = ((ap[0]*bx + ap[4]*by) + ap[8]*bz)  + ap[12];
  c3[1] = ((ap[1]*bx + ap[5]*by) + ap[9]*bz)  + ap[13];
  c3[2] = ((ap[2]*bx + ap[6]*by) + ap[10]*bz) + ap[14];
  c3[3] = 1.f;
#endif
  }

static void mulAffine(Matrix4x4& dst, const Matrix4x4& a, const Matrix4x4& b) {
  if(!isAffineMat(a) || !isAffineMat(b)) {
    dst = a*b;
    return;
    }
  mulAffineDirect(dst,a,b);
  }

static void mulSample(Matrix4x4& dst, const Matrix4x4& parent, const asset::AnimationSample& s) {
  if(!isAffineMat(parent)) {
    dst = parent*mkMatrix(s);
    return;
    }
  mulSampleDirect(dst,parent,s);
  }

void Pose::implMkSkeleton(const Matrix4x4 &mt) {
  if(skeleton==nullptr)
    return;
  auto& nodes      = skeleton->nodes;
  auto  BIP01_HEAD = skeleton->BIP01_HEAD;
  const bool hasHeadRot = (headRotX!=0 || headRotY!=0);
  const bool affine     = skeleton->nodesAffine && isAffineMat(mt);
  const size_t nNodes   = nodes.size();
  if(affine) {
    for(size_t i=0; i<nNodes; ++i) {
      const size_t     parent    = nodes[i].parent;
      const Matrix4x4& parentMat = parent<Resources::MAX_NUM_SKELETAL_NODES ? tr[parent] : mt;
      if(hasSamples[i])
        mulSampleDirect(tr[i],parentMat,base[i]); else
        mulAffineDirect(tr[i],parentMat,nodes[i].tr);
      if(hasHeadRot && i==BIP01_HEAD) {
        Matrix4x4& m = tr[i];
        m.rotateOY(headRotY);
        m.rotateOX(headRotX);
        }
      }
    } else {
    for(size_t i=0; i<nNodes; ++i) {
      const size_t     parent    = nodes[i].parent;
      const Matrix4x4& parentMat = parent<Resources::MAX_NUM_SKELETAL_NODES ? tr[parent] : mt;
      if(hasSamples[i])
        mulSample(tr[i],parentMat,base[i]); else
        mulAffine(tr[i],parentMat,nodes[i].tr);
      if(hasHeadRot && i==BIP01_HEAD) {
        Matrix4x4& m = tr[i];
        m.rotateOY(headRotY);
        m.rotateOX(headRotX);
        }
      }
    }
  }

void Pose::implMkSkeleton(const Tempest::Matrix4x4 &mt, size_t parent) {
  if(skeleton==nullptr)
    return;
  auto& nodes = skeleton->nodes;
  for(size_t i=0;i<nodes.size();++i){
    if(nodes[i].parent!=parent)
      continue;
    if(hasSamples[i])
      mulSample(tr[i],mt,base[i]); else
      mulAffine(tr[i],mt,nodes[i].tr);
    implMkSkeleton(tr[i],i);
    }
  }

void Pose::prepareFootIkCapture() {
  if(!skeletonDirty || !ik.isValid() || skeleton==nullptr)
    return;
  const uint64_t mask = ik.legAncestorMask();
  if(mask==0 || numBones>64 || !skeleton->ordered ||
     walk.needsApply() || lean.hasOffset() || !physical.empty() || physicalReturning) {
    flushSkeleton();
    return;
    }
  Matrix4x4 m = pos;
  m.translate(mkBaseTranslation());
  const auto& nodes      = skeleton->nodes;
  const auto  BIP01_HEAD = skeleton->BIP01_HEAD;
  const bool  hasHeadRot = (headRotX!=0 || headRotY!=0);
  const bool  affine     = skeleton->nodesAffine && isAffineMat(m);
  uint64_t    bits       = mask;
  if(affine) {
    while(bits!=0) {
      const size_t i = size_t(std::countr_zero(bits));
      bits &= bits - 1;
      if(i>=nodes.size())
        break;
      const size_t     parent    = nodes[i].parent;
      const Matrix4x4& parentMat = parent<Resources::MAX_NUM_SKELETAL_NODES ? tr[parent] : m;
      if(hasSamples[i])
        mulSampleDirect(tr[i],parentMat,base[i]); else
        mulAffineDirect(tr[i],parentMat,nodes[i].tr);
      if(hasHeadRot && i==BIP01_HEAD) {
        Matrix4x4& hm = tr[i];
        hm.rotateOY(headRotY);
        hm.rotateOX(headRotX);
        }
      }
    } else {
    while(bits!=0) {
      const size_t i = size_t(std::countr_zero(bits));
      bits &= bits - 1;
      if(i>=nodes.size())
        break;
      const size_t     parent    = nodes[i].parent;
      const Matrix4x4& parentMat = parent<Resources::MAX_NUM_SKELETAL_NODES ? tr[parent] : m;
      if(hasSamples[i])
        mulSample(tr[i],parentMat,base[i]); else
        mulAffine(tr[i],parentMat,nodes[i].tr);
      if(hasHeadRot && i==BIP01_HEAD) {
        Matrix4x4& hm = tr[i];
        hm.rotateOY(headRotY);
        hm.rotateOX(headRotX);
        }
      }
    }
  ik.capture(tr, numBones);
  }

const Animation::Sequence* Pose::solveNext(const AnimationSolver &solver, const Layer& lay) {
  auto sq = lay.seq;

  if(lay.seq->layer!=21 && (lay.bs & BS_ITEMINTERACT)==BS_ITEMINTERACT && itemUseSt!=itemUseDestSt) {
    int sA = itemUseSt, sB = itemUseSt, nextState = 0;
    if(itemUseSt<itemUseDestSt) {
      sB++;
      nextState = itemUseSt+1;
      } else {
      sB--;
      nextState = itemUseSt-1;
      }
    char scheme[64]={};
    sq->schemeName(scheme);

    const Animation::Sequence* ret = nullptr;
    if(itemUseSt>itemUseDestSt) {
      string_frm T_ID_SX_2_STAND("T_",scheme,"_S",itemUseSt,"_2_STAND");
      ret = solver.solveFrm(T_ID_SX_2_STAND);
      }

    if(ret==nullptr) {
      string_frm T_ID_Sa_2_Sb("T_",scheme,"_S",sA,"_2_S",sB);
      ret = solver.solveFrm(T_ID_Sa_2_Sb);
      }

    if(ret==nullptr && itemUseDestSt>=0)
      return sq;
    itemUseSt = nextState;
    return ret;
    }

  if(sq==rotation)
    return sq;

  return solver.solveNext(*sq);
  }

void Pose::addLayer(const Animation::Sequence *seq, BodyState bs, uint8_t comb, uint64_t tickCount) {
  if(seq==nullptr)
    return;
  Layer l;
  l.seq   = seq;
  l.sAnim = tickCount;
  l.sOrigin = tickCount;
  l.bs    = bs;
  l.comb  = comb;
  lay.push_back(l);
  onAddLayer(lay.back());
  std::sort(lay.begin(),lay.end(),[](const Layer& a,const Layer& b){
    return a.seq->layer<b.seq->layer;
    });
  updateLayerCache();
  }

void Pose::onAddLayer(Pose::Layer& l, LogicalInput::Cause cause, uint64_t at) {
  l.speed     = speedOf(l.seq);
  l.stopFrom  = 0; // a new animation is not held by the last one's hit stop
  l.catchFrom = 0;
  if(hasLayerEvents(l))
    hasEvents++;
  if(hasLayerNonGroundEvents(l))
    hasNonGroundEvents++;
  if(l.seq->isFly())
    isFlyCombined++;
  if(isTransitionSeq(l.seq))
    hasTransitions++;
  if(l.seq!=nullptr && (l.seq->data!=nullptr || (useXsomaSidecars && l.seq->xsoma!=nullptr)) && !seqData(l.seq).pfx.empty())
    hasPfx++;
  needToUpdate = true;
  pendingLayerPose = true;
  recordLogicalInput(LogicalInput::Kind::LayerSet,&l,at==uint64_t(-1) ? l.sOrigin : at,cause);
  }

void Pose::onRemoveLayer(const Pose::Layer &l, LogicalInput::Cause cause, uint64_t at) {
  recordLogicalInput(LogicalInput::Kind::LayerRemove,&l,at==uint64_t(-1) ? lastUpdate : at,cause);
  if(l.seq==rotation)
    rotation=nullptr;
  if(hasLayerEvents(l))
    hasEvents--;
  if(hasLayerNonGroundEvents(l))
    hasNonGroundEvents--;
  if(isTransitionSeq(l.seq) && hasTransitions>0)
    hasTransitions--;
  if(l.seq->isFly())
    isFlyCombined--;
  if(l.seq!=nullptr && (l.seq->data!=nullptr || (useXsomaSidecars && l.seq->xsoma!=nullptr)) && !seqData(l.seq).pfx.empty() && hasPfx>0)
    hasPfx--;
  // the layers under it take the bones back (AnimBlend sees the switch): even a still one
  needToUpdate = true;
  pendingLayerPose = true;
  }

void Pose::recordLogicalInput(LogicalInput::Kind kind, const Layer* layer, uint64_t at,
                              LogicalInput::Cause cause, uint64_t until) {
  if(!logicalInputEnabled)
    return;
  logicalInputQueue.emplace_back();
  auto& input=logicalInputQueue.back();
  input.kind=kind;
  input.cause=cause;
  input.at=at;
  input.until=until;
  input.combo=combo.len();
  if(layer!=nullptr) {
    input.sequence=layer->seq;
    input.start=layer->sAnim;
    input.origin=layer->sOrigin;
    input.speed=layer->speed;
    input.state=layer->bs;
    }
  }

void Pose::recordLogicalWeapon(WeaponState weapon, bool natural) {
  recordLogicalInput(LogicalInput::Kind::Weapon,nullptr,lastUpdate,
                     natural ? LogicalInput::Cause::Natural : LogicalInput::Cause::Explicit);
  if(logicalInputEnabled)
    logicalInputQueue.back().weapon=weapon;
  }

bool Pose::hasLayerEvents(const Pose::Layer& l) const {
  if(l.seq==nullptr || (l.seq->data==nullptr && !(useXsomaSidecars && l.seq->xsoma!=nullptr)))
    return false;
  const auto& d = seqData(l.seq);
  return !d.events.empty() || !d.mmStartAni.empty() || !d.gfx.empty();
  }

bool Pose::hasLayerNonGroundEvents(const Pose::Layer& l) const {
  if(l.seq==nullptr || (l.seq->data==nullptr && !(useXsomaSidecars && l.seq->xsoma!=nullptr)))
    return false;
  const auto& d = seqData(l.seq);
  return !d.events.empty() || !d.mmStartAni.empty();
  }

void Pose::processSfx(AnimationGroundSound &npc, uint64_t tickCount, uint64_t notBefore) {
  const auto from = std::max(lastUpdate,std::min(notBefore,tickCount));
  for(auto& i:lay)
    i.seq->processSfx(layerTime(i,from),i.sAnim,layerTime(i,tickCount),&npc,nullptr,useXsomaSidecars);
  }

void Pose::processSfx(AnimationSound& mob, uint64_t tickCount) {
  for(auto& i:lay)
    i.seq->processSfx(layerTime(i,lastUpdate),i.sAnim,layerTime(i,tickCount),nullptr,&mob,useXsomaSidecars);
  }

void Pose::processPfx(AnimationPfx& world, uint64_t tickCount) {
  if(hasPfx==0)
    return;
  for(auto& i:lay)
    i.seq->processPfx(layerTime(i,lastUpdate),i.sAnim,layerTime(i,tickCount),world,useXsomaSidecars);
  }

bool Pose::processEvents(uint64_t &barrier, uint64_t now, Animation::EvCount &ev, const LogicEventObserver* logic) const {
  if(hasEvents==0) {
    barrier=now;
    return false;
    }

  for(auto& i:lay) {
    if(logic!=nullptr && logic->fired!=nullptr) {
      struct Context { const LogicEventObserver* logic; const Layer* layer; uint64_t now; } context{logic,&i,now};
      Animation::LogicEventObserver observer;
      observer.context=&context;
      observer.fired=[](void* opaque, const Animation::LogicEvent& event) {
        const auto& ctx=*static_cast<Context*>(opaque);
        ctx.logic->fired(ctx.logic->context,ctx.layer->seq,ctx.layer->sOrigin,event,ctx.now);
        };
      i.seq->processEvents(layerTime(i,barrier),i.sAnim,layerTime(i,now),ev,&observer,useXsomaSidecars);
      } else {
      i.seq->processEvents(layerTime(i,barrier),i.sAnim,layerTime(i,now),ev,nullptr,useXsomaSidecars);
      }
    }
  barrier=now;
  return ev.any();
  }

void Pose::setObjectMatrix(const Tempest::Matrix4x4& obj, bool sync) {
  if(pos==obj)
    return;
  pos = obj;
  if(sync)
    mkSkeleton(pos); else
    needToUpdate = true;
  }

Tempest::Vec3 Pose::animMoveSpeed(uint64_t tickCount, uint64_t dt) const {
  // steps with the bow drawn: the legs' own
  const Tempest::Vec3 steps = walk.isActive() ? walk.move(dt) : Tempest::Vec3();
  for(size_t i=lay.size(); i>0; ) {
    --i;
    auto& lx = lay[i];
    if(!seqData(lx.seq).hasMoveTr)
      continue;
    if(lx.seq->reloadAnim)
      return steps;
    return lx.seq->speed(layerTime(lx,tickCount)-lx.sAnim,uint64_t(float(dt)*lx.speed),useXsomaSidecars) + steps;
    }
  return steps;
  }

bool Pose::isDefParWindow(uint64_t tickCount) const {
  for(auto& i:lay)
    if(i.seq->isDefParWindow(layerTime(i,tickCount)-i.sAnim,useXsomaSidecars))
      return true;
  return false;
  }

bool Pose::isDefWindow(uint64_t tickCount) const {
  for(auto& i:lay)
    if(i.seq->isDefWindow(layerTime(i,tickCount)-i.sAnim,useXsomaSidecars))
      return true;
  return false;
  }

bool Pose::isDefence(uint64_t tickCount) const {
  for(auto& i:lay) {
    if(i.bs==BS_PARADE && i.seq->isDefWindow(layerTime(i,tickCount)-i.sAnim,useXsomaSidecars))
      return true;
    }
  return false;
  }

Pose::CombatLayer Pose::logicalLayer(size_t index) const {
  const auto& layer=lay[index];
  return {layer.seq,layer.sAnim,layer.sOrigin,0,layer.speed,layer.comb,layer.bs};
  }

auto Pose::combatLayers(uint64_t tickCount) const -> std::vector<CombatLayer> {
  std::vector<CombatLayer> result;
  result.reserve(lay.size());
  for(const auto& i:lay)
    result.push_back({i.seq,i.sAnim,i.sOrigin,layerTime(i,tickCount),i.speed,i.comb,i.bs});
  return result;
  }

auto Pose::nextMeleeContact(uint64_t tickCount) const -> std::optional<MeleeContact> {
  std::optional<MeleeContact> result;
  for(const auto& layer:lay) {
    if(!layer.seq->isAttackAnim())
      continue;
    const auto& data = seqData(layer.seq);
    const auto played = layerTime(layer,tickCount)-layer.sAnim;
    const uint64_t segmentStart = combo.len()>0 && combo.len()<=data.defHitEnd.size() ? data.defHitEnd[combo.len()-1] : 0;
    const auto segmentEnd = uint64_t(layer.seq->atkTotalTime(combo.len(),useXsomaSidecars));
    for(const auto& event:data.events) {
      if(event.type!=asset::MdsEventType::OPTIMAL_FRAME)
        continue;
      for(const auto frame:event.frames) {
        const auto at = uint64_t(float(data.optimalFrame(frame))*1000.f/data.fpsRate);
        if(at<played || at<segmentStart || at>segmentEnd)
          continue;
        auto projected = layer;
        uint64_t contact = projected.sAnim+uint64_t(std::ceil(double(at)/double(projected.speed)));
        if(stopUntil!=0 && projected.stopFrom>0.f && projected.speed<projected.stopFrom && contact>stopUntil) {
          // Project endHitStop on a copy: the hold is followed by the same bounded catch-up.
          const auto resume = std::max(tickCount,stopUntil);
          const float base = projected.stopFrom;
          float speed = base;
          if(!isLoopSeq(projected.seq)) {
            const double held = double(layerTime(projected,resume)-projected.sAnim);
            const double due = double(resume>projected.dueStart ? resume-projected.dueStart : 0)*double(base);
            const double end = double(projected.seq->atkTotalTime(combo.len(),useXsomaSidecars));
            if(due>held && end>held) {
              const double left = std::max((end-due)/double(base),(end-held)/(1.5*double(base)));
              speed = float((end-held)/left);
              }
            }
          rebaseLayer(projected,speed,resume);
          contact = projected.sAnim+uint64_t(std::ceil(double(at)/double(projected.speed)));
          }
        contact = std::max(tickCount,contact);
        if(!result || contact<result->contact)
          result = MeleeContact{layer.seq,layer.sOrigin,contact};
        }
      }
    }
  return result;
  }

bool Pose::isJumpBack(uint64_t tickCount) const {
  for(auto& i:lay) {
    if(i.bs==BS_PARADE && seqData(i.seq).defWindow.empty())
      return true;
    if(i.bs==BS_PARADE && i.seq->isDefWindow(layerTime(i,tickCount)-i.sAnim,useXsomaSidecars))
      return true;
    }
  return false;
  }

bool Pose::isJumpAnim() const {
  for(auto& i:lay) {
    if(i.bs!=BS_JUMP || !isTransitionSeq(i.seq))
      continue;
    return true;
    }
  return false;
  }

bool Pose::isPrehit(uint64_t now) const {
  for(auto& i:lay)
    if(i.seq->isPrehit(i.sAnim,layerTime(i,now),useXsomaSidecars))
      return true;
  return false;
  }

bool Pose::isSettledStatic() const {
  if(lastUpdate==0 || trRevision==0 || needToUpdate || pendingLayerPose || blendingLayerPose ||
     !physical.empty() || physicalReturning || stopUntil!=0 || hasLayerTickWork() ||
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

const Animation::Sequence* Pose::continueCombo(const AnimationSolver &solver, const Animation::Sequence *sq,
                                               BodyState bs, uint64_t tickCount) {
  if(sq==nullptr)
    return nullptr;

  Layer* prev = nullptr;
  for(auto& i:lay)
    if(i.seq->layer==sq->layer) {
      prev = &i;
      break;
      }

  if(prev==nullptr) {
    combo = ComboState();
    recordLogicalInput(LogicalInput::Kind::Combo,nullptr,tickCount);
    return nullptr;
    }

  auto&    d     = seqData(prev->seq);
  uint64_t t     = layerTime(*prev,tickCount)-prev->sAnim;
  size_t   id    = combo.len()*2;

  if(0==d.defWindow.size() || 0==d.defHitEnd.size()) {
    if(!startAnim(solver,sq,prev->comb,bs,Pose::NoHint,tickCount))
      return nullptr;
    combo = ComboState();
    recordLogicalInput(LogicalInput::Kind::Combo,nullptr,tickCount);
    return sq;
    }

  if(seqData(sq).defHitEnd.size()==0) {
    // hit -> block
    startAnim(solver,sq,prev->comb,bs,Pose::Force,tickCount);
    combo = ComboState();
    recordLogicalInput(LogicalInput::Kind::Combo,nullptr,tickCount);
    return sq;
    }

  if(id+1>=d.defWindow.size()) {
    combo.setBreak();
    recordLogicalInput(LogicalInput::Kind::Combo,nullptr,tickCount);
    return nullptr;
    }

  if(!(d.defWindow[id+0]<t && t<=d.defWindow[id+1])) {
    if(prev->seq->name==sq->name && seqData(sq).defHitEnd.size()>0) {
      combo.setBreak();
      recordLogicalInput(LogicalInput::Kind::Combo,nullptr,tickCount);
      }
    return nullptr;
    }

  if(combo.isBreak())
    return nullptr;

  if(prev->seq->name!=sq->name) {
    startAnim(solver,sq,prev->comb,bs,Pose::Force,tickCount);
    combo = ComboState();
    recordLogicalInput(LogicalInput::Kind::Combo,nullptr,tickCount);
    return sq;
    }

  if(combo.len()<d.defHitEnd.size()) {
    // the next blow of the combo is no longer held by the last one's hit stop; it goes on from the
    // hit end at the layer's own pace
    if(prev->stopFrom>0.f)
      prev->speed = prev->stopFrom;
    else if(prev->catchFrom>0.f)
      prev->speed = prev->catchFrom;
    prev->stopFrom = prev->catchFrom = 0;
    const uint64_t back = uint64_t(double(d.defHitEnd[combo.len()])/double(prev->speed));
    prev->sAnim = prev->sOrigin = tickCount - std::min(tickCount,back);
    }
  combo.incLen();
  recordLogicalInput(LogicalInput::Kind::Combo,prev,tickCount);
  return prev->seq;
  }

uint16_t Pose::comboLength() const {
  return combo.len();
  }

const Tempest::Matrix4x4 Pose::rootNode() const {
  size_t id = 0;
  if(skeleton->rootNodes.size())
    id = skeleton->rootNodes[0];

  const auto& nodes = skeleton->nodes;
  if(id>=nodes.size())
    return Matrix4x4::mkIdentity();

  auto ret = hasSamples[id] ? mkMatrix(base[id]) : nodes[id].tr;
  return ret;
  }

const Matrix4x4 Pose::rootBone() const {
  size_t id = 0;
  if(skeleton->rootNodes.size())
    id = skeleton->rootNodes[0];
  return tr[id];
  }

const Tempest::Matrix4x4& Pose::bone(size_t id) const {
  return tr[id];
  }

size_t Pose::boneCount() const {
  return numBones;
  }

size_t Pose::findNode(std::string_view b) const {
  if(skeleton!=nullptr)
    return skeleton->findNode(b);
  return size_t(-1);
  }

void Pose::setHeadRotation(float dx, float dz) {
  headRotX = dx;
  headRotY = dz;
  }

bool Pose::updateGaze(const Gaze::Input& in) {
  if(gaze.isIdle()) {
    if(skeletonDirty)
      flushSkeleton();
    gaze.syncFromSkeleton(tr,numBones);
    }
  if(!gaze.update(in))
    return false;
  if(deferSkeleton)
    skeletonDirty = true; else
    mkSkeleton(pos);
  return true;
  }

std::string Pose::animNames() const {
  std::string s;
  for(auto& i:lay)
    if(i.seq!=nullptr)
      s += (s.empty() ? "" : " ") + i.seq->name;
  return s;
  }

void Pose::setHalt(const Animation::Sequence* stand, float weight) {
  haltSeq = weight>0.f ? stand : nullptr;
  haltK   = haltSeq!=nullptr ? std::min(weight,1.f) : 0.f;
  }

bool Pose::applyHalt(uint64_t now) {
  if(haltSeq==nullptr || (useXsomaSidecars && haltSeq->xsoma!=nullptr) || haltSeq->data==nullptr || !(haltK>0.f))
    return false;
  auto&        d      = *haltSeq->data;
  const size_t idSize = d.nodeIndex.size();
  if(d.numFrames==0 || idSize==0 || d.samples.size()<size_t(d.numFrames)*idSize)
    return false;
  // the stand plays its own time under the weight: the body breathes
  const bool  loop = haltSeq->animCls==Animation::Loop;
  const auto  k    = AnimSample::keys(now,d.fpsRate,loop ? d.loopFrames() : d.numFrames,loop,false);
  const auto* a    = &d.samples[k.a*idSize];
  const auto* b    = &d.samples[k.b*idSize];
  const float w    = haltK*haltK*(3.f-2.f*haltK);
  for(size_t i=0; i<idSize; ++i) {
    const size_t idx = d.nodeIndex[i];
    if(idx>=numBones || hasSamples[idx]!=S_Valid)
      continue;
    base[idx] = mix(base[idx],mix(a[i],b[i],k.t),w);
    }
  return true;
  }

bool Pose::updateReach(const Reach::Input& in) {
  if(!reach.update(in))
    return false;
  if(deferSkeleton)
    skeletonDirty = true; else
    mkSkeleton(pos);
  return true;
  }

bool Pose::updateFlinch(const Flinch::Input& in) {
  if(!flinch.update(in))
    return false;
  if(deferSkeleton)
    skeletonDirty = true; else
    mkSkeleton(pos);
  return true;
  }

bool Pose::updateAim(const Aim::Input& in) {
  if(!aim.update(in))
    return false;
  if(deferSkeleton)
    skeletonDirty = true; else
    mkSkeleton(pos);
  return true;
  }

uint64_t Pose::layerTime(const Layer& l, uint64_t t) {
  if(l.speed==1.f || t<=l.sAnim)
    return t;
  return l.sAnim + uint64_t(double(t-l.sAnim)*double(l.speed));
  }

float Pose::speedOf(const Animation::Sequence* seq) const {
  if(seq==nullptr)
    return 1;
  for(auto& i:speeds)
    if(i.first==seq->name)
      return i.second;
  return 1;
  }

void Pose::setAnimSpeed(std::string_view name, float k) {
  auto record=[&] {
    if(!logicalInputEnabled) return;
    recordLogicalInput(LogicalInput::Kind::Speed,nullptr,lastUpdate);
    logicalInputQueue.back().name=name;
    logicalInputQueue.back().speed=k;
    };
  for(size_t i=0; i<speeds.size(); ++i)
    if(speeds[i].first==name) {
      if(speeds[i].second!=k)
        record();
      if(k==1.f)
        speeds.erase(speeds.begin()+ptrdiff_t(i)); else
        speeds[i].second = k;
      return;
      }
  if(k!=1.f) {
    speeds.emplace_back(std::string(name),k);
    record();
    }
  }

void Pose::setLayerSpeed(const Animation::Sequence* seq, float k, uint64_t now) {
  for(auto& l:lay)
    if(l.seq==seq && k>0.f) {
      // a layer started this very tick takes the pace from its start
      if(now>l.sAnim) {
        const double played = double(layerTime(l,now)-l.sAnim);
        l.sAnim = now-uint64_t(played/double(k));
        }
      l.speed = k;
      l.catchFrom = 0; // a speed set on purpose; a hit stop under way still keeps it (endHitStop)
      recordLogicalInput(LogicalInput::Kind::Speed,&l,now);
      }
  }

bool Pose::rebaseLayer(Layer& l, float k, uint64_t at) {
  if(k<=0.f)
    return false;
  if(at<=l.sAnim) {
    l.speed = k;
    return true;
    }
  const double played = double(layerTime(l,at)-l.sAnim);
  const double back   = played/double(k);
  if(back>=double(at))
    return false; // the start would fall before the game's: the layer keeps its pace
  l.sAnim = at-uint64_t(back);
  l.speed = k;
  return true;
  }

void Pose::hitStop(uint64_t until, float k) {
  // from the last shown frame: the time up to it is played and its events are given, none twice
  for(auto& l:lay) {
    if(l.stopFrom==0.f) {
      // one still making up an earlier stop keeps that one's schedule
      l.stopFrom = l.catchFrom>0.f ? l.catchFrom : l.speed;
      if(l.catchFrom==0.f)
        l.dueStart = l.sAnim;
      }
    if(!rebaseLayer(l,l.stopFrom*k,lastUpdate))
      l.stopFrom = 0;
    recordLogicalInput(LogicalInput::Kind::HitStop,&l,lastUpdate,
                       LogicalInput::Cause::Explicit,std::max(stopUntil,until));
    }
  stopUntil = std::max(stopUntil,until);
  }

void Pose::endHitStop() {
  for(auto& l:lay) {
    // a speed set meanwhile (setLayerSpeed) stays
    if(l.stopFrom>0.f && l.speed<l.stopFrom) {
      // The hold is a loan: the rest of a one-off animation plays faster and ends when it would have
      // without it (at most 1.5 times as fast), so the fighter's next move comes on time. A held
      // attacker otherwise struck its next blow ~0.2 s late, after the struck one had raised its guard
      const float base = l.stopFrom;
      float       k    = base;
      if(!isLoopSeq(l.seq)) {
        const double played = double(layerTime(l,lastUpdate))-double(l.sAnim);
        const double due    = double(lastUpdate>l.dueStart ? lastUpdate-l.dueStart : 0)*double(base);
        const double end    = double(l.seq->atkTotalTime(combo.len(),useXsomaSidecars));
        if(due>played && end>played) {
          const double left = std::max((end-due)/double(base),(end-played)/(1.5*double(base)));
          k = float((end-played)/left);
          }
        }
      if(rebaseLayer(l,k,lastUpdate))
        l.catchFrom = k>base ? base : 0.f;
      }
    l.stopFrom = 0;
    recordLogicalInput(LogicalInput::Kind::HitStopEnd,&l,lastUpdate);
    }
  stopUntil = 0;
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
  if(d.numFrames==0 || idSize==0 || d.samples.size()<size_t(d.numFrames)*idSize)
    return false;
  const float  f  = std::clamp(at,0.f,1.f)*float(d.numFrames-1);
  const size_t fa = std::min(size_t(f),size_t(d.numFrames-1));
  const size_t fb = std::min(fa+1,size_t(d.numFrames-1));
  const float  a  = f-float(fa);
  auto local = [&](size_t node) {
    for(size_t i=0; i<idSize; ++i)
      if(d.nodeIndex[i]==node)
        return mkMatrix(mix(d.samples[fa*idSize+i],d.samples[fb*idSize+i],a));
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

bool Pose::updateAimWalk(const AimWalk::Input& in) {
  if(!walk.update(in))
    return false;
  if(deferSkeleton)
    skeletonDirty = true; else
    mkSkeleton(pos);
  return true;
  }

bool Pose::updateBowDraw(const BowDraw::Input& input) {
  // the reload: where the drawing hand takes the arrow (the animation at that moment), relative to the chest
  BowDraw::Input in = input;
  size_t chest = size_t(-1), hand = size_t(-1), elbow = size_t(-1);
  if(in.reload>=0.f)
    in.reloadTime = animDuration(BowDraw::ReloadAnim);
  in.own = in.reload>=0.f && isOwnReload();
  if(in.own && skeleton!=nullptr) {
    // the own clip from the quiver: its hand and head at its first frame relative to the neck
    const size_t neck = skeleton->findNode("BIP01 NECK"), rh = skeleton->findNode("BIP01 R HAND"),
                 hd   = skeleton->findNode("BIP01 HEAD");
    in.ownKnown = neck!=size_t(-1) && rh!=size_t(-1) && hd!=size_t(-1) &&
                  animRelative(BowDraw::ReloadAnim,0,neck,rh,in.ownHand0) &&
                  animRelative(BowDraw::ReloadAnim,0,neck,hd,in.ownHead0);
    }
  else if(in.reload>=0.f && bowDraw.grabNodes(chest,hand,elbow))
    in.grabKnown = animRelative(BowDraw::ReloadAnim,BowDraw::GrabAt,chest,hand,in.grabHand) &&
                   animRelative(BowDraw::ReloadAnim,BowDraw::GrabAt,chest,elbow,in.grabElbow);
  if(!bowDraw.update(in))
    return false;
  if(deferSkeleton)
    skeletonDirty = true; else
    mkSkeleton(pos);
  return true;
  }

bool Pose::updateQuiverHand(const QuiverHand::Input& in) {
  if(!qhand.update(in))
    return false;
  if(deferSkeleton)
    skeletonDirty = true; else
    mkSkeleton(pos);
  return true;
  }

bool Pose::updateLean(const Lean::Input& in) {
  if(!lean.update(in))
    return false;
  if(deferSkeleton)
    skeletonDirty = true; else
    mkSkeleton(pos);
  return true;
  }

bool Pose::updateFootIk(const FootIk::Input& in) {
  if(!ik.update(in))
    return false;
  if(deferSkeleton)
    skeletonDirty = true; else
    mkSkeleton(pos);
  return true;
  }

void Pose::setAnimRotate(const AnimationSolver &solver, WalkBit walkMode, uint64_t tickCount, WeaponState fightMode, AnimationSolver::TurnType turn, int dir) {
  const Animation::Sequence *sq = nullptr;
  if(dir==0) {
    if(rotation!=nullptr) {
      if(stopAnim(rotation->name))
        rotation = nullptr;
      }
    return;
    }
  if(bodyState()!=BS_STAND)
    return;

  enum AnimationSolver::Anim ani;
  if(turn==AnimationSolver::TurnType::Whirl) {
    ani = (dir<0)?AnimationSolver::Anim::WhirlL:AnimationSolver::Anim::WhirlR;
    } else {
    ani = (dir<0)?AnimationSolver::Anim::RotL:AnimationSolver::Anim::RotR;
    }

  sq = solver.solveAnim(ani,fightMode,walkMode,*this);
  if(rotation!=nullptr) {
    if(sq!=nullptr && rotation->name==sq->name)
      return;
    if(!stopAnim(rotation->name))
      return;
    }
  if(sq==nullptr)
    return;
  if(startAnim(solver,sq,0,BS_FLAG_FREEHANDS,Pose::NoHint,tickCount)) {
    rotation = sq;
    return;
    }
  }

const Animation::Sequence* Pose::setAnimItem(const AnimationSolver &solver, uint64_t tickCount, std::string_view scheme, int state) {
  string_frm T_ID_STAND_2_S0("T_",scheme,"_STAND_2_S0");
  const Animation::Sequence *sq = solver.solveFrm(T_ID_STAND_2_S0);
  if(startAnim(solver,sq,0,BS_ITEMINTERACT,Pose::NoHint,tickCount)) {
    itemUseSt     = 0;
    itemUseDestSt = state;
    return sq;
    }
  return nullptr;
  }

bool Pose::stopItemStateAnim(const AnimationSolver& solver, uint64_t tickCount) {
  if(itemUseSt<0)
    return true;
  itemUseDestSt = -1;
  for(auto& i:lay)
    if(i.bs==BS_ITEMINTERACT) {
      auto next = solveNext(solver,i);
      if(next==nullptr)
        continue;
      onRemoveLayer(i,LogicalInput::Cause::Explicit,tickCount);
      i.seq   = next;
      i.sAnim = tickCount;
      i.sOrigin = tickCount;
      onAddLayer(i,LogicalInput::Cause::Explicit,tickCount);
      }
  updateLayerCache();
  return true;
  }

void Pose::interruptItemUse() {
  bool removed = false;
  for(size_t i=0;i<lay.size();) {
    if(lay[i].bs==BS_ITEMINTERACT) {
      onRemoveLayer(lay[i]);
      lay.erase(lay.begin()+std::ptrdiff_t(i));
      removed = true;
      } else {
      ++i;
      }
    }
  if(removed)
    updateLayerCache();
  itemUseSt = itemUseDestSt = -1;
  }

const Matrix4x4* Pose::transform() const {
  return tr;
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
  blend.probe(p.blend);
  p.valid    = skeleton!=nullptr;
  p.skeleton = skeleton;
  p.numBones = skeleton!=nullptr ? std::min(numBones,skeleton->nodes.size()) : 0;
  if(!p.valid)
    return;

  // the bones as the animation has them, without the object matrix, the root moved to x=z=0
  // like mkSkeleton does
  auto&     nodes = skeleton->nodes;
  Matrix4x4 m[Resources::MAX_NUM_SKELETAL_NODES];
  bool      done[Resources::MAX_NUM_SKELETAL_NODES] = {};
  const Matrix4x4 root = rootNode();
  Matrix4x4 org = Matrix4x4::mkIdentity();
  org.translate(Vec3(rootShift.x-root.at(3,0),0,rootShift.z-root.at(3,2)));

  for(size_t i=0; i<p.numBones; ++i) {
    // parents first, whatever the order of the nodes
    size_t chain[Resources::MAX_NUM_SKELETAL_NODES];
    size_t n = 0;
    for(size_t b=i; b<p.numBones && !done[b] && n<p.numBones; b=nodes[b].parent)
      chain[n++] = b;
    while(n>0) {
      const size_t b      = chain[--n];
      const size_t parent = nodes[b].parent;
      const auto   mat    = hasSamples[b] ? mkMatrix(base[b]) : nodes[b].tr;
      m[b]    = (parent<p.numBones ? m[parent] : org)*mat;
      done[b] = true;
      }
    p.joint[i] = Vec3(m[i].at(3,0),m[i].at(3,1),m[i].at(3,2));
    }
  }

Vec3 Pose::mkBaseTranslation() {
  if(numBones==0)
    return Vec3();

  size_t id = 0;
  if(skeleton->rootNodes.size())
    id = skeleton->rootNodes[0];

  float bx = 0.f, by = 0.f, bz = 0.f;
  const auto& nodes = skeleton->nodes;
  if(id<nodes.size()) {
    if(hasSamples[id]) {
      bx = base[id].position.x;
      by = base[id].position.y;
      bz = base[id].position.z;
      } else {
      bx = nodes[id].tr.at(3,0);
      by = nodes[id].tr.at(3,1);
      bz = nodes[id].tr.at(3,2);
      }
    }

  // rootShift: the root of a clip on a curve is that far off the body, which travels on a straight line
  // (a body that stands pressed into a wall is not carried by the loop under the stand)
  const float carried = 1.f-haltWeight()*haltWeight()*(3.f-2.f*haltWeight());
  float dx = bx-rootShift.x*carried;
  float dy = 0;
  float dz = bz-rootShift.z*carried;

  if((flag&NoTranslation)==NoTranslation) {
    dy = by;
    // dy = b0.at(3,1) - translateY();
    }

  return Vec3(-dx,-dy,-dz);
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
