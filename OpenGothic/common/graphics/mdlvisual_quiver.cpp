#include "mdlvisual.h"
#include "resources.h"
#include "settings.h"
#include "gameservices.h"
#include "camera.h"
#include "mdlvisual_internal.h"

#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/renderrig.h"
#include "game/serialize.h"
#include "physics/dynamicworld.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "worldchunksruntime.h"
#include "utils/workers.h"

#include <algorithm>
#include <chrono>
#include <cmath>

using namespace Tempest;
using namespace MdlVisualInternal;

namespace {

constexpr uint32_t ArrowSaveMagic=0x31525041u; // APR1, independent of the NPC/visual layout.
constexpr uint16_t ArrowSaveVersion=1;
constexpr size_t MaxArrowSaveName=512;

bool readArrowName(Serialize& fin, std::string& value) {
  uint32_t size=0;
  fin.read(size);
  if(size==0 || size>MaxArrowSaveName)
    return false;
  value.resize(size);
  fin.readBytes(value.data(),size);
  return value.find('\0')==std::string::npos;
  }

}

bool MdlVisual::stickArrow(ItemView&& arrow, size_t bone, const Matrix4x4& worldMatrix,
                           std::string_view visualName) {
  if(arrow.isEmpty() || skeleton==nullptr || bone>=skeleton->nodes.size() || bone>=skInst->boneCount() ||
     !validRenderFrame(worldMatrix))
    return false;
  const auto& animated=skInst->bone(bone);
  double inverse[3][3];
  if(!validRenderFrame(animated) || !inverseBasis(animated,inverse))
    return false;
  AuxVisualState::ArrowPin pin;
  pin.visual=visualName;
  pin.bone=bone;
  pin.local.identity();
  // Keep the complete arrow basis, including scale. Subtract world translations first so
  // an impact far from the origin retains its small offset from the animated bone.
  for(int c=0; c<4; ++c)
    for(int r=0; r<3; ++r) {
      double value=0;
      for(int k=0; k<3; ++k) {
        const double v=c<3 ? double(worldMatrix.at(c,k)) : double(worldMatrix.at(3,k))-animated.at(3,k);
        value+=inverse[r][k]*v;
        }
      pin.local.set(c,r,float(value));
      }
  if(!validRenderFrame(pin.local))
    return false;
  arrow.setObjMatrix(renderedBone(bone)*pin.local);
  addTextureOwner(arrow);
  pin.view=std::move(arrow);
  auto& arrows = ensureAux().stuckArrows;
  if(arrows.size()>=MaxStuckArrows)
    arrows.erase(arrows.begin());
  arrows.push_back(std::move(pin));
  return true;
  }

void MdlVisual::saveStuckArrows(Serialize& fout) const {
  fout.write(ArrowSaveMagic,ArrowSaveVersion);
  fout.write(skeleton!=nullptr ? skeleton->name() : std::string_view());
  uint32_t count=0;
  if(aux) {
    for(const auto& pin:aux->stuckArrows)
      if(!pin.visual.empty() && skeleton!=nullptr && pin.bone<skeleton->nodes.size())
        ++count;
    }
  fout.write(count);
  if(!aux)
    return;
  for(const auto& pin:aux->stuckArrows) {
    if(pin.visual.empty() || skeleton==nullptr || pin.bone>=skeleton->nodes.size())
      continue;
    fout.write(pin.visual,skeleton->nodes[pin.bone].name,pin.local);
    }
  }

bool MdlVisual::loadStuckArrows(Serialize& fin, World& world) {
  const auto* residency=world.chunkResidency();
  Resources::TextureLoadScope textureLoadScope(textureOwnerKnown && textureOwnerSpatial && residency &&
      residency->textureDistance(ChunkId::fromPosition(textureOwnerPosition.x,textureOwnerPosition.z))>2);
  clearStuckArrows();
  if(!Settings::physicsFlags().arrowSticking)
    return true;
  try {
    uint32_t magic=0,count=0;
    uint16_t version=0;
    std::string savedSkeleton;
    fin.read(magic,version);
    if(magic!=ArrowSaveMagic || version!=ArrowSaveVersion ||
       !readArrowName(fin,savedSkeleton) || skeleton==nullptr || savedSkeleton!=skeleton->name())
      return false;
    fin.read(count);
    if(count>MaxStuckArrows)
      return false;
    std::vector<AuxVisualState::ArrowPin> loaded;
    loaded.reserve(count);
    for(uint32_t i=0; i<count; ++i) {
      AuxVisualState::ArrowPin pin;
      std::string boneName;
      if(!readArrowName(fin,pin.visual) || !readArrowName(fin,boneName))
        return false;
      fin.read(pin.local);
      pin.bone=skeleton->findNode(boneName);
      double inverse[3][3];
      if(pin.bone>=skeleton->nodes.size() || pin.bone>=skInst->boneCount() ||
         !validRenderFrame(pin.local) || !inverseBasis(pin.local,inverse))
        return false;
      for(int c=0; c<4; ++c)
        for(int r=0; r<3; ++r)
          if(std::abs(pin.local.at(c,r))>100000000.f)
            return false;
      // a loaded arrow has no effect: the save keeps none
      pin.view=ItemView(world.addView(pin.visual));
      addTextureOwner(pin.view);
      if(pin.view.isEmpty())
        return false;
      pin.view.setObjMatrix(renderedBone(pin.bone)*pin.local);
      loaded.push_back(std::move(pin));
      }
    if(!loaded.empty())
      ensureAux().stuckArrows=std::move(loaded);
    return true;
    } catch(const std::exception&) {
    return false;
    }
  }

void MdlVisual::clearStuckArrows() {
  if(!aux || aux->stuckArrows.empty())
    return;
  aux->stuckArrows.clear();
  pruneAuxIfUnused();
  }

size_t MdlVisual::stuckArrowCount() const {
  return aux ? aux->stuckArrows.size() : size_t(0);
  }

bool MdlVisual::stuckArrowProbe(size_t index, ArrowPinProbe& out) const {
  if(!aux || index>=aux->stuckArrows.size())
    return false;
  const auto& pin=aux->stuckArrows[index];
  if(pin.view.isEmpty())
    return false;
  out.bone=pin.bone;
  out.local=pin.local;
  out.world=pin.view.view().node(0).position();
  return true;
  }

MdlVisual::QuiverState& MdlVisual::ensureQuiver() {
  if(!quiverState)
    quiverState = std::make_unique<QuiverState>();
  return *quiverState;
  }

const Quiver& MdlVisual::quiver() const {
  static const Quiver empty;
  return quiverState ? quiverState->quiv : empty;
  }

void MdlVisual::setQuiverTaken(int n) {
  if(n==0 && !quiverState)
    return;
  ensureQuiver().quiv.setTaken(n);
  }

float MdlVisual::quiverCostUs() const { return quiverState ? quiverState->stepUs : 0.f; }
float MdlVisual::quiverCpu() const { return quiverState ? quiverState->cpuUs : 0.f; }
int MdlVisual::quiverRayCount() const { return quiverState ? quiverState->rays : 0; }
float MdlVisual::quiverRayCost() const { return quiverState ? quiverState->rayUs : 0.f; }
float MdlVisual::quiverClearance() const { return quiverState ? quiverState->clear : 0.f; }

void MdlVisual::setQuiver(const Quiver::State& st, MeshObjects::Mesh&& body, std::vector<MeshObjects::Mesh>&& arrows,
                          std::vector<Tempest::Matrix4x4>&& arrowLocal) {
  if(!st.on || skeleton==nullptr) {
    clearQuiver();
    return;
    }
  auto& qs = ensureQuiver();
  auto& quiv = qs.quiv;
  // the fit is the armour's and the skeleton's: a new count of arrows keeps it (and the swing)
  Quiver::Fit fit = quiv.fit();
  std::vector<size_t>  near    = quiv.near();
  std::vector<uint8_t> nearLeg = quiv.nearLeg();
  std::vector<size_t>  wide    = quiv.wide();
  std::vector<size_t>  above   = quiv.above();
  if(!fit.valid || quiv.state().body!=st.body || quiv.state().skeleton!=st.skeleton) {
    std::vector<Quiver::SkinPoint> bind;
    quiverPoints(true,bind);
    fit = Quiver::fit(*skeleton,bind);
    // the points near it behind the side and by it (the bow drawn): both, once each
    const Quiver::Fit bowFit = Quiver::bowPlace(fit);
    std::vector<size_t>  nearB, aboveB;
    std::vector<uint8_t> nearLegB;
    Quiver::nearPoints(fit,*skeleton,bind,near,nearLeg);
    Quiver::nearPoints(bowFit,*skeleton,bind,nearB,nearLegB);
    for(size_t i=0; i<nearB.size(); ++i)
      if(std::find(near.begin(),near.end(),nearB[i])==near.end()) {
        near.push_back(nearB[i]);
        nearLeg.push_back(i<nearLegB.size() ? nearLegB[i] : 0);
        }
    Quiver::widePoints(fit,*skeleton,bind,near,wide);
    Quiver::abovePoints(fit,*skeleton,bind,above);
    Quiver::abovePoints(bowFit,*skeleton,bind,aboveB);
    for(auto id:aboveB)
      if(std::find(above.begin(),above.end(),id)==above.end())
        above.push_back(id);
    qs.ground = QuiverState::Ground();
    }
  quiv.set(st,fit,std::move(body),std::move(arrows),std::move(arrowLocal));
  quiv.setNear(std::move(near),std::move(nearLeg));
  quiv.setWide(std::move(wide));
  quiv.setAbove(std::move(above));
  addTextureOwner(quiv);
  syncAttaches();
  }

void MdlVisual::clearQuiver() {
  quiverState.reset();
  }

void MdlVisual::quiverPoints(bool bind, std::vector<Quiver::SkinPoint>& out) const {
  out.clear();
  if(skeleton==nullptr)
    return;
  const size_t n = bind ? skeleton->tr.size() : std::min(skeleton->tr.size(),skInst->boneCount());
  std::vector<Matrix4x4> bones(n);
  for(size_t i=0; i<n; ++i)
    bones[i] = bind ? skeleton->tr[i] : renderedBone(i);
  quiverPoints(bones.data(),n,out);
  }

void MdlVisual::quiverPoints(const Matrix4x4* bones, size_t n, std::vector<Quiver::SkinPoint>& out) const {
  out.clear();
  if(skeleton==nullptr)
    return;
  const ProtoMesh* pm = view.protoMesh();
  if(pm==nullptr)
    return;
  // the skin on a render rig: its bones solved from Gothic's, each point on the Gothic node of its bone
  std::vector<Matrix4x4> rig;
  size_t                 skinN = 0;
  const Matrix4x4*       skin  = skinOf(bones,n,rig,skinN);
  for(const auto& v:pm->skinVertexData()) {
    Quiver::SkinPoint p;
    float weight = 0, best = 0;
    for(size_t r=0; r<4; ++r) {
      if(!(v.weights[r]>0.f) || v.boneId[r]>=skinN)
        continue;
      Vec3 part(v.pos[r][0],v.pos[r][1],v.pos[r][2]);
      skin[v.boneId[r]].project(part);
      p.pos  += part*v.weights[r];
      p.src   = size_t(&v-pm->skinVertexData().data());
      weight += v.weights[r];
      if(v.weights[r]>best) {
        best   = v.weights[r];
        p.bone = bodyRig!=nullptr ? bodyRig->sourceOf(v.boneId[r]) : v.boneId[r];
        }
      }
    if(weight>0.f) {
      p.pos = p.pos/weight;
      out.push_back(p);
      }
    }
  // the armour's rigid parts without a node of their own hang on the bone of their name
  for(size_t i=0; i<pm->attach.size() && i<pm->attachPoints.size(); ++i) {
    if(pm->attach[i].hasNode)
      continue;
    const size_t bone = skeleton->findNode(pm->attach[i].name);
    if(bone>=n)
      continue;
    for(auto pt:pm->attachPoints[i]) {
      bones[bone].project(pt);
      out.push_back({pt,bone});
      }
    }
  }

// the calling thread's CPU time, µs: the quiver's own share of a step, apart from the thread being put aside;
// read only while the bench measures (a call per quiver and frame is not the game's), 0 otherwise
static double threadCpuUs(bool on) {
  if(!on)
    return 0;
  return Workers::threadCpuUs();
  }

bool MdlVisual::updateQuiver(const Npc& npc, uint64_t dt) {
  if(!quiverState)
    return false;
  auto& qs = *quiverState;
  auto& quiv = qs.quiv;
  if(!quiv.isShown() || skeleton==nullptr || quiv.bone()>=skInst->boneCount())
    return false;
  // the place on the belt (reports/archery/2026-11-12-quiver-to-hand): by the side while the bow is drawn. The right
  // hand slides it there while the left takes the bow off the back (the drawing's frames with the right hand by the
  // hip), and back while it is put away; else it goes there in SlideTime
  {
    const auto  win = [](float p, float a, float b) {
      const float x = std::clamp((p-a)/(b-a),0.f,1.f);
      return x*x*(3.f-2.f*x);
      };
    float drawP = -1.f;
    float sheathP = -1.f;
    if(skInst->hasAnimTransitions()) {
      drawP = npc.animProgress("T_MOVE_2_BOWMOVE");
      if(drawP<0.f)
        drawP = npc.animProgress("T_BOW_2_BOWRUN");
      sheathP = npc.animProgress("T_BOWMOVE_2_MOVE");
      if(sheathP<0.f)
        sheathP = npc.animProgress("T_BOWRUN_2_BOW");
      }
    float s = quiv.slideNow();
    qs.hand = 0;
    if(drawP>=0.f) {
      s = std::max(s,win(drawP,Quiver::DrawSlideFrom,Quiver::DrawSlideTo));
      if(s<1.f || drawP<Quiver::DrawSlideTo+Quiver::HandShare)
        qs.hand = win(drawP,Quiver::DrawSlideFrom-Quiver::HandShare,Quiver::DrawSlideFrom)*
                  (1.f-win(drawP,Quiver::DrawSlideTo,Quiver::DrawSlideTo+Quiver::HandShare));
      }
    else if(sheathP>=0.f) {
      s = std::min(s,1.f-win(sheathP,Quiver::SheathSlideFrom,Quiver::SheathSlideTo));
      qs.hand = win(sheathP,Quiver::SheathSlideFrom-Quiver::HandShare,Quiver::SheathSlideFrom)*
                (1.f-win(sheathP,Quiver::SheathSlideTo,Quiver::SheathSlideTo+Quiver::HandShare));
      }
    else {
      const float target = npc.weaponState()==WeaponState::Bow ? 1.f : 0.f;
      const float step   = float(dt)*0.001f/Quiver::SlideTime;
      s = target>s ? std::min(target,s+step) : std::max(target,s-step);
      }
    quiv.setSlide(s);
  }
  // far or not drawn: at rest, not computed
  const auto* cam = GameServices::inst().camera();
  const Vec3  at  = npc.position();
  if(view.isEmpty() || (cam!=nullptr && (cam->originLwc()-at).length()>Quiver::SimDistance)) {
    quiv.rest();
    return false;
    }
  // the thread's CPU time is read outside the wall time it is set against (its own call is not the quiver's)
  const bool   cpuOn = Quiver::measureGround; // once: the bench may turn it on meanwhile
  const double cpu0  = threadCpuUs(cpuOn);
  const auto   t0   = std::chrono::steady_clock::now();
  qs.rays  = 0;
  qs.rayUs = 0;
  const auto&  sk   = *skeleton;
  const size_t n    = std::min(sk.tr.size(),skInst->boneCount());
  const size_t spineBone = quiv.spineBone()<n ? quiv.spineBone() : quiv.bone();
  const auto&  pelvisNow = renderedBone(quiv.bone());
  // the ground: looked for only when the tube comes near it (the pelvis low: a roll, sneaking, sitting); standing,
  // walking and running it never does. Near: closer than GroundNear, till farther than GroundFar again. Rays down the
  // world's collision round the pelvis and under the tube, again when they have moved
  Quiver::Ground ground;
  {
    Vec3 mid, bottom;
    const float lowest = quiv.lowest(pelvisNow,renderedBone(spineBone),&mid,&bottom);
    const Vec3  hip    = {pelvisNow.at(3,0),pelvisNow.at(3,1),pelvisNow.at(3,2)};
    float       floorY = at.y;
    const bool  cached = qs.ground.valid &&
                         std::hypot(hip.x-qs.ground.at.x,hip.z-qs.ground.at.z)<100.f;
    if(cached && qs.ground.plane.on)
      floorY = std::max(floorY,qs.ground.plane.at.y);
    qs.clear = lowest-floorY;
    qs.near  = qs.clear<(qs.near ? Quiver::GroundFar : Quiver::GroundNear);
    if(qs.near) {
      if(!cached || std::hypot(hip.x-qs.ground.at.x,hip.z-qs.ground.at.z)>Quiver::GroundResample ||
         std::abs(hip.y-qs.ground.at.y)>Quiver::GroundResample ||
         std::hypot(bottom.x-qs.ground.bottom.x,bottom.z-qs.ground.bottom.z)>Quiver::GroundResample)
        {
        const auto r0 = std::chrono::steady_clock::now();
        lookForGround(npc,hip,mid,bottom);
        qs.rayUs = float(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-r0).count());
        }
      ground = qs.ground.plane;
      }
  }
  if(ground.on && quiv.restsOnGround(pelvisNow)) {
    qs.stepUs = float(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t0).count());
    qs.cpuUs  = float(threadCpuUs(cpuOn)-cpu0);
    return false;
    }
  // the right leg and arm: the hit zones' capsules, fitted to the worn armour
  static thread_local std::vector<HitZones::Posed>     caps;
  static thread_local std::vector<Quiver::Obstacle>    obs;
  static thread_local std::vector<Matrix4x4>           bones;
  obs.clear();
  bones.resize(n);
  for(size_t i=0; i<n; ++i)
    bones[i] = renderedBone(i);
  hitZones.posed(bones.data(),n,1.f,caps);
  for(auto& c:caps) {
    if(c.bone>=sk.nodes.size())
      continue;
    const std::string_view name = sk.nodes[c.bone].name;
    const bool leg = name=="BIP01 R THIGH" || name=="BIP01 R CALF" || name=="BIP01 R FOOT";
    if(leg || name=="BIP01 R FOREARM" || name=="BIP01 R HAND")
      obs.push_back({c.a,c.b,c.r,leg ? Quiver::Leg : Quiver::Arm});
    }
  // the armour's flaps and the legs' skin near the quiver: its points; with the ground near, the far ones too
  if(const ProtoMesh* pm = view.protoMesh()) {
    static thread_local std::vector<Matrix4x4> rig;
    size_t           skinN = 0;
    const Matrix4x4* skin  = skinOf(bones.data(),n,rig,skinN);
    const auto& sv   = pm->skinVertexData();
    const auto& legs = quiv.nearLeg();
    const size_t nNear = quiv.near().size();
    const size_t nAll  = nNear + (ground.on ? quiv.wide().size() : 0);
    for(size_t k=0; k<nAll; ++k) {
      const size_t id = k<nNear ? quiv.near()[k] : quiv.wide()[k-nNear];
      if(id>=sv.size())
        continue;
      const auto& v = sv[id];
      Vec3  p;
      float weight = 0;
      for(size_t r=0; r<4; ++r) {
        if(!(v.weights[r]>0.f) || v.boneId[r]>=skinN)
          continue;
        Vec3 part(v.pos[r][0],v.pos[r][1],v.pos[r][2]);
        skin[v.boneId[r]].project(part);
        p      += part*v.weights[r];
        weight += v.weights[r];
        }
      if(weight>0.f) {
        p = p/weight;
        obs.push_back({p,p,0.f,k>=nNear ? Quiver::Body : (k<legs.size() && legs[k]!=0 ? Quiver::Leg : Quiver::Flap)});
        }
      }
    }
  // the bow and a two-hander on the back
  for(auto* att:{&bow,&sword})
    for(auto& p:carriedPoints(*att,att==&bow ? "ZS_BOW" : "ZS_LONGSWORD"))
      obs.push_back({p,p,0.f,Quiver::Carried});
  // the lift (reports/archery/2026-11-05-quiver-reload): the bow aimed or the reload, the trunk (the armour's points
  // over the mouth with their normals, the bind's turned by their bone) and the head (as BowDraw's: BIP01 HEAD to
  // ZS_HELMET, 10 cm) push the arrows over the mouth; the reload's arrow drawn out takes the tube with it
  Quiver::Lift lift;
  {
    const auto bs = npc.bodyStateMasked() & BS_MAX;
    // the stance of the aim only: the bow coming up, up and the reload, standing (not stepping with it drawn, not the
    // run, the walk, the sneak with the bow)
    const auto& ps = pose();
    lift.aim = npc.weaponState()==WeaponState::Bow && (bs==BS_AIMNEAR || bs==BS_AIMFAR || bs==(BS_HIT & BS_MAX)) &&
               npc.aimWalk()<0.05f &&
               (ps.isInAnim("S_BOWAIM") || ps.isInAnim("S_BOWSHOOT") || ps.isInAnim("T_BOWRELOAD") ||
                ps.isInAnim("T_BOWWALK_2_BOWAIM") || ps.isInAnim("T_BOWRUN_2_BOWAIM") ||
                ps.isInAnim("T_BOWAIM_2_BOWSHOOT"));
    lift.out = lift.aim ? pose().bowDrawIk().drawOut() : -1.f;
    }
  if(lift.aim) {
    if(const ProtoMesh* pm = view.protoMesh()) {
      const auto& sv = pm->skinVertexData();
      // the skin's bones now and bound (a body on a render rig: the rig's bones solved from Gothic's)
      static thread_local std::vector<Matrix4x4> rigNow, rigBind;
      size_t skinN = 0, bindN = 0;
      const Matrix4x4* skin = skinOf(bones.data(),n,rigNow,skinN);
      const Matrix4x4* bind = skinOf(sk.tr.data(),n,rigBind,bindN);
      skinN = std::min(skinN,bindN);
      // the bones' turns from the bind pose, once a bone
      static thread_local std::vector<Matrix4x4> turns;
      static thread_local std::vector<uint8_t>   turnSet;
      turns.resize(skinN);
      turnSet.assign(skinN,0);
      for(auto id:quiv.above()) {
        if(id>=sv.size())
          continue;
        const auto& v = sv[id];
        Vec3  p;
        float weight = 0, most = 0;
        size_t b = size_t(-1);
        for(size_t r=0; r<4; ++r) {
          if(!(v.weights[r]>0.f) || v.boneId[r]>=skinN)
            continue;
          Vec3 part(v.pos[r][0],v.pos[r][1],v.pos[r][2]);
          skin[v.boneId[r]].project(part);
          p      += part*v.weights[r];
          weight += v.weights[r];
          if(v.weights[r]>most) {
            most = v.weights[r];
            b    = v.boneId[r];
            }
          }
        if(!(weight>0.f) || b>=skinN)
          continue;
        // the normal of the bind pose turned as its bone is: the bone now against the bone bound
        if(!turnSet[b]) {
          Matrix4x4 inv = bind[b];
          inv.inverse();
          turns[b]   = skin[b]*inv;
          turnSet[b] = 1;
          }
        const Matrix4x4& turn = turns[b];
        Vec3 nv(v.norm[0],v.norm[1],v.norm[2]), o(0,0,0);
        turn.project(nv);
        turn.project(o);
        Quiver::Obstacle t;
        t.a = t.b = p/weight;
        t.kind = Quiver::Trunk;
        t.n = Vec3::normalize(nv-o);
        obs.push_back(t);
        }
      }
    // the bench's: the drawing hand, the middle of its forearm and the arrow in it
    const size_t hn = sk.findNode("BIP01 R HAND"), fn = sk.findNode("BIP01 R FOREARM"), sn = sk.findNode("ZS_RIGHTHAND");
    if(hn<n && fn<n) {
      auto at = [&](size_t i) { return Vec3(bones[i].at(3,0),bones[i].at(3,1),bones[i].at(3,2)); };
      lift.hand   = true;
      lift.handAt = at(hn);
      lift.foreAt = (at(fn)+at(hn))*0.5f;
      if(sn<n && pose().bowDrawIk().arrowInHand()) {
        const Vec3 ax = Vec3::normalize(Vec3(-bones[sn].at(0,0),-bones[sn].at(0,1),-bones[sn].at(0,2)));
        lift.arrow = true;
        lift.nock  = at(sn)-ax*23.f;
        lift.tip   = at(sn)+ax*71.f;
        }
      }
    const size_t hd = sk.findNode("BIP01 HEAD"), cr = sk.findNode("ZS_HELMET");
    if(hd<n && cr<n)
      obs.push_back({Vec3(bones[hd].at(3,0),bones[hd].at(3,1),bones[hd].at(3,2)),
                     Vec3(bones[cr].at(3,0),bones[cr].at(3,1),bones[cr].at(3,2)),10.f,Quiver::Head});
    }
  const size_t spine = spineBone;
  quiv.step(bones[quiv.bone()],bones[spine],obs,float(dt)*0.001f,ground,lift);
  qs.stepUs = float(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t0).count());
  qs.cpuUs  = float(threadCpuUs(cpuOn)-cpu0);
  return true;
  }

void MdlVisual::lookForGround(const Npc& npc, const Vec3& hip, const Vec3& mid, const Vec3& bottom) {
  // rays down round the pelvis (three, 30 cm off) and under the tube (its middle and bottom now): a plane fitted
  // to where they hit, raised to the highest of them so no hit is over it; fewer than three: level at the highest
  auto& qs = ensureQuiver();
  qs.ground        = QuiverState::Ground();
  qs.ground.at     = hip;
  qs.ground.bottom = bottom;
  const auto* phys = npc.world().physic();
  if(phys==nullptr)
    return;
  Vec3 hit[5];
  int  hits = 0;
  Vec3 from[5];
  for(int i=0; i<3; ++i) {
    const float a = float(i)*2.f*float(M_PI)/3.f;
    from[i] = {hip.x+30.f*std::cos(a),hip.y,hip.z+30.f*std::sin(a)};
    }
  from[3] = mid;
  from[4] = bottom;
  // During a teleport the pose can still be at the departure point.
  // Retry the whole fit when covered, without caching a partial plane.
  for(const auto& p:from)
    if(!phys->terrainReady(p,p))
      return;
  qs.ground.valid = true;
  for(auto& p:from) {
    ++qs.rays;
    const float top = std::max(p.y,hip.y);
    const auto  r   = phys->rayStatic(Vec3(p.x,top+60.f,p.z),Vec3(p.x,top-150.f,p.z));
    if(r.hasCol)
      hit[hits++] = r.v;
    }
  if(hits==0)
    return;
  auto& g = qs.ground.plane;
  g.on = true;
  g.n  = {0,1,0};
  g.at = hit[0];
  for(int i=1; i<hits; ++i)
    if(hit[i].y>g.at.y)
      g.at = hit[i];
  if(hits<3)
    return;
  // y = a x + b z + c by least squares about the mean
  Vec3 mean;
  for(int i=0; i<hits; ++i)
    mean += hit[i];
  mean = mean/float(hits);
  double sxx=0, sxz=0, szz=0, sxy=0, szy=0;
  for(int i=0; i<hits; ++i) {
    const double x = hit[i].x-mean.x, z = hit[i].z-mean.z, y = hit[i].y-mean.y;
    sxx += x*x; sxz += x*z; szz += z*z; sxy += x*y; szy += z*y;
    }
  const double det = sxx*szz-sxz*sxz;
  if(std::abs(det)<1e-3)
    return;
  const float a = float((sxy*szz-szy*sxz)/det), b = float((szy*sxx-sxy*sxz)/det);
  const Vec3  n = Vec3::normalize(Vec3(-a,1.f,-b));
  if(n.y<0.5f)
    return;
  float up = 0;
  for(int i=0; i<hits; ++i)
    up = std::max(up,Vec3::dotProduct(hit[i]-mean,n));
  g.n  = n;
  g.at = mean + n*up;
  }

std::vector<Vec3> MdlVisual::carriedPoints(const LazyItemAttach& att, std::string_view slot) const {
  // the points of a thing on the back (the bow, a two-hander) in the world; a bow, a morph mesh, by its bounds:
  // a bent stave
  std::vector<Vec3> ret;
  const ProtoMesh* pm = att.view ? att.view->protoMesh() : nullptr;
  if(pm==nullptr || att.bone!=slot || att.boneId>=skInst->boneCount())
    return ret;
  const auto& m = renderedBone(att.boneId);
  if(!pm->points.empty()) {
    for(size_t i=0; i<pm->points.size(); i+=8) {
      auto p = pm->points[i];
      m.project(p);
      ret.push_back(p);
      }
    return ret;
    }
  const Vec3* b    = pm->bbox();
  const float half = std::max(std::abs(b[0].x),std::abs(b[1].x));
  for(int i=0; i<=20; ++i) {
    const float x = -half + 2.f*half*float(i)/20.f;
    Vec3 p = {x,0,b[1].z-(b[1].z-b[0].z)*(x/half)*(x/half)};
    m.project(p);
    ret.push_back(p);
    }
  return ret;
  }

Quiver::Probe MdlVisual::quiverProbe() const {
  if(!quiverState || !quiverState->quiv.isShown() || skeleton==nullptr || quiverState->quiv.bone()>=skInst->boneCount())
    return {};
  const auto& quiv = quiverState->quiv;
  std::vector<Quiver::SkinPoint> posed;
  quiverPoints(false,posed);
  std::vector<bool> leftSide(skeleton->nodes.size(),false), trunk(skeleton->nodes.size(),false);
  for(size_t i=0; i<skeleton->nodes.size(); ++i) {
    const auto& name = skeleton->nodes[i].name;
    leftSide[i] = name.find(" L ")!=std::string::npos;
    trunk[i]    = name=="BIP01" || name.find("PELVIS")!=std::string::npos || name.find("SPINE")!=std::string::npos;
    }
  const size_t spine = quiv.spineBone()<skInst->boneCount() ? quiv.spineBone() : quiv.bone();
  auto pr = quiv.probe(renderedBone(quiv.bone()),renderedBone(spine),posed,Quiver::legBones(*skeleton),
                    Quiver::armBones(*skeleton),carriedPoints(bow,"ZS_BOW"),carriedPoints(sword,"ZS_LONGSWORD"),
                    leftSide,trunk);
  // the right hand on it as it slides (QuiverHand)
  pr.hand     = pose().quiverHandIk().weight();
  pr.handMiss = pose().quiverHandIk().miss();
  return pr;
  }

std::vector<Tempest::Vec3> MdlVisual::quiverSurface(int rings, int around) const {
  if(!quiverState || !quiverState->quiv.isShown() || skeleton==nullptr || quiverState->quiv.bone()>=skInst->boneCount())
    return {};
  const auto& quiv = quiverState->quiv;
  const size_t spine = quiv.spineBone()<skInst->boneCount() ? quiv.spineBone() : quiv.bone();
  return quiv.surface(renderedBone(quiv.bone()),renderedBone(spine),rings,around);
  }
