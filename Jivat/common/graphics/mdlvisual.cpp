#include "mdlvisual.h"
#include "resources.h"
#include "mdlvisual_internal.h"
#include "frameprofile.h"
#include "loadprobe.h"

#include "graphics/hair/hairhelmet.h"
#include "graphics/mesh/ikmath.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/renderrig.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/worldview.h"
#include "game/gamerules.h"
#include "game/serialize.h"
#include "objvisual.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <Tempest/Log>

#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>
#include <set>

using namespace Tempest;
using namespace MdlVisualInternal;

namespace MdlVisualInternal {

bool inverseBasis(const Matrix4x4& m, double inverse[3][3]) {
  const double a=m.at(0,0), b=m.at(1,0), c=m.at(2,0);
  const double d=m.at(0,1), e=m.at(1,1), f=m.at(2,1);
  const double g=m.at(0,2), h=m.at(1,2), i=m.at(2,2);
  const double det=a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g);
  if(!std::isfinite(det) || std::abs(det)<1e-12)
    return false;
  inverse[0][0]=(e*i-f*h)/det; inverse[0][1]=(c*h-b*i)/det; inverse[0][2]=(b*f-c*e)/det;
  inverse[1][0]=(f*g-d*i)/det; inverse[1][1]=(a*i-c*g)/det; inverse[1][2]=(c*d-a*f)/det;
  inverse[2][0]=(d*h-e*g)/det; inverse[2][1]=(b*g-a*h)/det; inverse[2][2]=(a*e-b*d)/det;
  return true;
  }

bool validRenderFrame(const Matrix4x4& m) {
  for(int c=0; c<4; ++c)
    for(int r=0; r<4; ++r)
      if(!std::isfinite(m.at(c,r)))
        return false;
  return std::abs(m.at(0,3))<1e-5f && std::abs(m.at(1,3))<1e-5f &&
         std::abs(m.at(2,3))<1e-5f && std::abs(m.at(3,3)-1.f)<1e-5f;
  }

Vec3 asidePoint(const Vec3& head, const Vec3& target, float yaw, float pitch) {
  const Vec3  d   = target - head;
  const float len = std::sqrt(d.x*d.x + d.z*d.z);
  if(len<=1.f)
    return target;
  const float c = std::cos(yaw), s = std::sin(yaw);
  const Vec3  r = {d.x*c - d.z*s, 0, d.x*s + d.z*c};
  return head + Vec3(r.x, d.y + len*std::tan(pitch), r.z);
  }

}

MdlVisual::MdlVisual()
  :skInst(std::make_unique<Pose>()) {
  pos.identity();
  }

MdlVisual::MdlVisual(MdlVisual&&) = default;
MdlVisual& MdlVisual::operator=(MdlVisual&&) = default;

MdlVisual::~MdlVisual() {
  }

void MdlVisual::save(Serialize &fout, const Npc&) const {
  fout.write(fgtMode);
  if(skeleton!=nullptr)
    fout.write(skeleton->name()); else
    fout.write(std::string(""));
  solver.save(fout);
  skInst->save(fout);
  }

void MdlVisual::save(Serialize& fout, const Interactive&) const {
  solver.save(fout);
  skInst->save(fout);
  }

void MdlVisual::load(Serialize& fin, Npc& npc) {
  clearStuckArrows();
  clearPhysicalPose();
  std::string s;

  fin.read(fgtMode);
  fin.read(s);
  npc.setVisual(s);

  solver.load(fin);
  skInst->load(fin,solver);
  if(skeleton!=nullptr)
    rebindAttaches(*skeleton);
  }

void MdlVisual::load(Serialize& fin, Interactive&) {
  clearStuckArrows();
  clearPhysicalPose();
  solver.load(fin);
  skInst->load(fin,solver);
  if(skeleton!=nullptr)
    rebindAttaches(*skeleton);
  }

// Mdl_SetVisual
// An independent MDM can be shared by actors with different visual skeletons.
// Recheck the actual destination on both equipment and skeleton changes.
static bool bodyFits(const ProtoMesh* model,const Skeleton* target) {
  if(!model || !target || model->fitsSkin(*target)) return true;
  const auto* render=Resources::renderRigOfMesh(model->fname);
  if(render && render->fits(*target) && model->fitsSkin(render->skeleton())) return true;
  Log::e("Incompatible body ",model->fname," for ",target->name());
  return false;
  }

void MdlVisual::setVisual(const Skeleton *v) {
  if(v!=skeleton && !bodyFits(view.protoMesh(),v)) clearVisualBody();
  if(v!=skeleton)
    clearStuckArrows();
  clearPhysicalPose();
  if(v!=nullptr)
    rebindAttaches(*v);
  solver.setSkeleton(v);
  prefetchedWeapon = WeaponState::NoWeapon;
  skInst->setSkeleton(v);
  gazeValid = skInst->isGazeValid();

  skeleton        = v;
  rightHandBoneId = v!=nullptr ? v->findNode("ZS_RIGHTHAND") : size_t(-1);
  leftHandBoneId  = v!=nullptr ? v->findNode("ZS_LEFTHAND")  : size_t(-1);
  rootBoneId      = v!=nullptr ? v->findRole(BoneRole::Root) : size_t(-1);
  const bool rigChanged = bindBodyRig();
  hitZones.setSkeleton(v);
  setObjMatrix(pos); // invalidate obj matrix
  if(rigChanged)
    syncAttaches();
  }

void MdlVisual::touchWater(uint64_t tickCount) {
  if(!wetBody)
    wetBody = std::make_unique<WetBody>(WetBody{{},tickCount});
  }

void MdlVisual::updateWetness(const Npc& npc, uint64_t tickCount) {
  const float depth  = npc.wadingDepth(); // the game's own "in water" begins at the knee
  const bool inWater = depth>BodyWetness::MinDepthCm || npc.isSwim() || npc.isDive();
  float reached = 0;
  if(npc.isDive())
    reached = BodyWetness::WholeBody;
  else if(npc.isSwim())
    reached = 160.f; // to the chin
  else if(inWater)
    reached = depth;
  const float dt = tickCount>wetBody->tick ? float(tickCount-wetBody->tick)*0.001f : 0.f;
  wetBody->tick = tickCount;
  BodyWetness::step(wetBody->state,dt,reached);
  showWetness();
  if(wetBody->state.amount<=0.f && !inWater)
    wetBody.reset();
  }

void MdlVisual::showWetness() {
  if(!wetBody)
    return;
  const auto& st = wetBody->state;
  view.setBodyWet(BodyWetness::pack(st.amount,st.line));
  head.view.setBodyWet(BodyWetness::pack(BodyWetness::head(st),BodyWetness::WholeBody));
  }

Vec2 MdlVisual::wetness() const {
  return wetBody ? Vec2(wetBody->state.amount,wetBody->state.line) : Vec2();
  }

MdlVisual::AuxVisualState::AuxVisualState() = default;
MdlVisual::AuxVisualState::~AuxVisualState() = default;

MdlVisual::AuxVisualState& MdlVisual::ensureAux() {
  if(!aux)
    aux = std::make_unique<AuxVisualState>();
  return *aux;
  }

void MdlVisual::pruneAuxIfUnused() {
  if(!aux)
    return;
  const auto& a = *aux;
  if(!a.ammunition.isEmpty() || !a.ammunition.bone.empty() || a.ammunition.boneId!=size_t(-1))
    return;
  if(!a.stateItm.isEmpty() || !a.stateItm.bone.empty() || a.stateItm.boneId!=size_t(-1))
    return;
  if(!a.item.empty() || !a.stuckArrows.empty() || !a.effects.empty())
    return;
  if(!a.muted.empty() || a.pfx || a.torch.view || !a.hnpcVisualName.empty() || a.hnpcVisual)
    return;
  if(!a.renderedPose.empty() || !a.renderedMask.empty())
    return;
  aux.reset();
  }

MdlVisual::GroomRigState& MdlVisual::ensureGroomRig() {
  if(!groomRig) {
    groomRig = std::make_unique<GroomRigState>();
    if(bodyRig!=nullptr && aux) {
      for(auto& e:aux->effects)
        e.view.setMesh(&view,bodySkin());
      if(aux->hnpcVisual)
        aux->hnpcVisual->setMesh(&view,bodySkin());
      }
    }
  return *groomRig;
  }

void MdlVisual::pruneGroomRigIfUnused() {
  if(!groomRig || bodyRig!=nullptr)
    return;
  if(groomRig->groom.view.isEmpty() && groomRig->hairV2.view.isEmpty() &&
     !groomRig->xsomaPose && groomRig->rigPalette.empty() && groomRig->hybridLegacyBaseTr.empty())
    groomRig.reset();
  }

const std::vector<Tempest::Matrix4x4>* MdlVisual::bodySkin() const {
  return (bodyRig!=nullptr && groomRig) ? &groomRig->rigPalette : nullptr;
  }

const Matrix4x4* MdlVisual::skinPalette(size_t& count) const {
  if(bodyRig!=nullptr) {
    if(groomRig && groomRig->rigPaletteValid && groomRig->rigPalette.size()>=bodyRig->bones()) {
      count = groomRig->rigPalette.size();
      return groomRig->rigPalette.data();
      }
    count = 0;
    return nullptr;
    }
  count = skInst->boneCount();
  return (!aux || aux->renderedPose.empty()) ? skInst->transform() : aux->renderedPose.data();
  }

const Skeleton* MdlVisual::skinSkeleton() const {
  return bodyRig!=nullptr ? &bodyRig->skeleton() : skeleton;
  }

bool MdlVisual::bindBodyRig() {
  const RenderRig* const was   = bodyRig;
  const ProtoMesh*       proto = view.protoMesh();
  const RenderRig*       rig   = proto!=nullptr && skeleton!=nullptr ? Resources::renderRigOfMesh(proto->fname) : nullptr;
  std::string why;
  if(rig!=nullptr && !rig->fits(*skeleton))
    why = "is put on \""+std::string(skeleton->name())+"\", not on the rig's source: drawn on it";
  else if(rig!=nullptr && !proto->fitsSkin(rig->skeleton()))
    why = "has an incompatible skin palette, drawn on the visual's skeleton";
  if(!why.empty()) {
    // once for a body, a skeleton and a rig: each NPC so dressed would repeat it
    static std::mutex            sync;
    static std::set<std::string> told;
    const std::string key = std::string(rig->name())+"|"+proto->fname+"|"+std::string(skeleton->name());
    std::lock_guard<std::mutex> guard(sync);
    if(told.insert(key).second)
      Log::e("render rig ",rig->name(),": body \"",proto->fname,"\" ",why);
    rig = nullptr;
    }
  const bool rigChanged = (rig != was);
  if(rigChanged && was != nullptr && aux) {
    // Detach effect emitters from groomRig->rigPalette before modifying or pruning GroomRigState.
    for(auto& e:aux->effects)
      e.view.setMesh(&view, nullptr);
    if(aux->hnpcVisual)
      aux->hnpcVisual->setMesh(&view, nullptr);
    }
  if(rig!=nullptr) {
    if(groomRig) {
      auto& gr = *groomRig;
      if(was!=rig) {
        gr.rigGait = gr.rigGaitNow = RenderRig::Gait();
        gr.rigPaletteValid         = false;
        gr.hybridOverlayActive     = false;
        gr.hasCachedLeanInput      = false;
        gr.lastXsomaBaseSeq        = nullptr;
        gr.lastXsomaBaseOrigin     = 0;
        std::vector<Matrix4x4>{}.swap(gr.rigPalette);
        std::vector<Matrix4x4>{}.swap(gr.hybridLegacyBaseTr);
        gr.xsomaPose.reset();
        } else if(gr.xsomaPose && gr.xsomaPose->sourceSkeleton()!=skeleton) {
        gr.xsomaPose.reset();
        std::vector<Matrix4x4>{}.swap(gr.hybridLegacyBaseTr);
        }
      }
    }
  else if(groomRig) {
    auto& gr = *groomRig;
    if(was!=rig)
      gr.rigGait = gr.rigGaitNow = RenderRig::Gait();
    gr.rigPaletteValid     = false;
    gr.hybridOverlayActive = false;
    gr.hasCachedLeanInput  = false;
    gr.lastXsomaBaseSeq    = nullptr;
    gr.lastXsomaBaseOrigin = 0;
    std::vector<Matrix4x4>{}.swap(gr.rigPalette);
    std::vector<Matrix4x4>{}.swap(gr.hybridLegacyBaseTr);
    gr.xsomaPose.reset();
    }
  bodyRig = rig;
  if(bodyRig==nullptr)
    pruneGroomRigIfUnused();
  syncXsomaBinding();
  view.setSkeleton(rig!=nullptr ? &rig->skeleton() : skeleton);
  if(faceState && faceState->face.hasSkin())
    faceState->face.bindSkin(skinSkeleton(),bodyRig,head.boneId);
  if(!rigChanged)
    return false;
  if(rig!=nullptr && aux) {
    // the effects on the skin (burning, spells): the new body's emitter mesh and its bones
    for(auto& e:aux->effects)
      e.view.setMesh(&view,bodySkin());
    if(aux->hnpcVisual)
      aux->hnpcVisual->setMesh(&view,bodySkin());
    }
  return true;
  }

void MdlVisual::beginBodyPoseBatch() {
  deferBodyPose = true;
  bodyPoseDirty = false;
  }

void MdlVisual::endBodyPoseBatch(const Npc* npc) {
  if(!deferBodyPose)
    return;
  deferBodyPose = false;
  if(bodyPoseDirty) {
    bodyPoseDirty = false;
    FrameProfile::Scope timing(FrameProfile::Zone::PaletteCpu,FrameProfile::watchedActor(npc));
    pushBodyPose();
    // A retargeted render rig can fall back to bind even when its source pose is ready.
    if(npc!=nullptr && LoadProbe::enabled() && skeleton && !bodyRig && view.protoMesh() && skInst->hasSampledPose()) {
      static std::once_flag first;
      std::call_once(first,[] {
        Tempest::Log::i("[loadprobe-ready] name=npc_sampled_pose t_ms=",LoadProbe::msSince(LoadProbe::origin()));
        });
      }
    }
  }

Matrix4x4 MdlVisual::attachMatrix(size_t node) const {
  Matrix4x4 m;
  if(bodyRig!=nullptr && groomRig && groomRig->rigPaletteValid &&
     groomRig->rigPalette.size()>=bodyRig->bones() &&
     bodyRig->socket(node,groomRig->rigPalette.data(),m))
    return m;
  return renderedBone(node);
  }

const Matrix4x4* MdlVisual::skinOf(const Matrix4x4* bones, size_t n, std::vector<Matrix4x4>& rig, size_t& count) const {
  if(bodyRig!=nullptr) {
    rig.resize(bodyRig->bones());
    // without the legs' memory: these poses are not the drawn one (the bind pose, a pose asked for a fit)
    const auto& rc = skInst->reachIk();
    const RenderRig::Hands rigHands{
      rigHold,
      {std::max(rigWorld, rc.weight(0)), std::max(rigWorld, rc.weight(1))},
      rc.openHandWeight(0),
      rc.openHandWeight(1)
      };
    if(bodyRig->solve(bones,n,rig.data(),rigHands)) {
      count = rig.size();
      return rig.data();
      }
    count = 0;  // too few Gothic bones: no skin
    return rig.data();
    }
  count = n;
  return bones;
  }

void MdlVisual::setYTranslationEnable(bool e) {
  if(e)
    skInst->setFlags(Pose::NoFlags); else
    skInst->setFlags(Pose::NoTranslation);
  }

void MdlVisual::setVisualBody(World& owner, MeshObjects::Mesh&& body) {
  implSetBody(nullptr,owner,std::move(body),0);
  }

void MdlVisual::setVisualBody(WorldView& owner, MeshObjects::Mesh&& body) {
  if(!bodyFits(body.protoMesh(),skeleton)) return;
  // Mobsi keep their solver and pose while only these draw instances leave residency.
  attach.clear();
  if(auto proto=body.protoMesh())
    for(const auto& slot:proto->attach)
      if(!slot.hasNode)
        setSlotAttachment(owner.addAtachView(slot,0),slot.name);
  view=std::move(body);
  refreshBounds();
  bodyDetached=false;
  addTextureOwner(view);
  bindBodyRig();
  pushBodyPose();
  if(aux) {
    for(auto& slot:aux->item) {
      slot.view.restore(owner);
      addTextureOwner(slot.view);
      }
    }
  syncAttaches();
  }

void MdlVisual::clearVisualBody() {
  prefetchedWeapon = WeaponState::NoWeapon;
  skInst->releaseSamples();
  view={};
  refreshBounds();
  bindBodyRig();  // no body, no rig: the effects on its skin let go of the palette
  attach.clear();
  if(aux) {
    for(auto& slot:aux->item)
      slot.view.release();
    }
  clearQuiver();
  bodyDetached=true;
  }

size_t MdlVisual::bodyNodesCount() const {
  size_t count=view.nodesCount();
  for(const auto& slot:attach)
    count+=slot.view.nodesCount();
  if(aux) {
    for(const auto& slot:aux->item)
      count+=slot.view.nodesCount();
    }
  return count;
  }

// Mdl_SetVisualBody
void MdlVisual::setVisualBody(Npc& npc, MeshObjects::Mesh &&h, MeshObjects::Mesh &&body, int32_t version) {
  const auto instance=npc.world().rules().symbolName(npc.instanceSymbol());
  if(!instance.empty())
    if(const auto* own=Resources::loadCharacterHead(instance))
      h=npc.world().addView(own);
  const std::string_view headBone =
      (skeleton!=nullptr && skeleton->BIP01_HEAD<skeleton->nodes.size())
          ? std::string_view(skeleton->nodes[skeleton->BIP01_HEAD].name)
          : std::string_view("BIP01 HEAD");
  bind(head,std::move(h),headBone);
  // the strands of an own head: GRM2/GRM1 vertex-pulling SSBO (Phase H0/H1) or legacy GRM1 meshlets (JIVAT_HAIR_V2=0)
  const auto* proto = head.view.protoMesh();
  const HairAsset* hairAsset = (!instance.empty() && HairLodParams::v2Enabled())
                                   ? Resources::loadCharacterHairAsset(instance, proto != nullptr ? proto->head.get() : nullptr)
                                   : nullptr;
  if(hairAsset!=nullptr && npc.world().view()!=nullptr) {
    auto& gr = ensureGroomRig();
    bind(gr.groom,MeshObjects::Mesh(),headBone);
    gr.hairV2.view = npc.world().view()->addHair(hairAsset);
    bind(gr.hairV2,headBone);
    gr.hairV2.view.setAsGhost(hnpcFlagGhost);
    } else {
    const ProtoMesh* strands=!instance.empty() ? Resources::loadCharacterGroom(instance) : nullptr;
    if(groomRig || strands!=nullptr) {
      auto& gr = ensureGroomRig();
      gr.hairV2.view.reset();
      bind(gr.groom,strands!=nullptr ? npc.world().addView(strands) : MeshObjects::Mesh(),headBone);
      gr.groom.view.setAsGhost(hnpcFlagGhost);
      }
    }
  // a new view of the head: the face goes to it again (the anims go on)
  const auto* hm = headMesh();
  const auto* fp = proto!=nullptr ? proto->face.get() : nullptr;
  if(faceState || (hm!=nullptr && (fp!=nullptr || !hm->skin.empty()))) {
    auto& fs = ensureFace();
    fs.face.setup(hm,fp);
    // the jumps of the eyes repeat for the same npc (the test bench)
    fs.eyes.setup(fs.face.eyes(),uint32_t(npc.instanceSymbol()));
    }
  implSetBody(&npc,npc.world(),std::move(body),version);
  head.view.setAsGhost(hnpcFlagGhost);
  head.view.setFatness(npc.fatness());
  }

const GltfHeadMesh* MdlVisual::headMesh() const {
  const auto* proto=head.view.protoMesh();
  return proto!=nullptr ? proto->head.get() : nullptr;
  }



void MdlVisual::setBody(Npc& npc, MeshObjects::Mesh&& a, const int32_t version) {
  implSetBody(&npc,npc.world(),std::move(a),version);
  setObjMatrix(pos);
  }

void MdlVisual::setArmor(Npc& npc, MeshObjects::Mesh&& armor) {
  // NOTE: Giant_Bug have no version tag in attachments;
  // Light dragon hunter armour has broken attachment with no tags
  // Big dragon hunter armour has many atachments with version tags
  implSetBody(&npc,npc.world(),std::move(armor),-1);
  setObjMatrix(pos);
  }

void MdlVisual::implSetBody(Npc* npc, World& world, MeshObjects::Mesh&& body, const int32_t version) {
  if(!bodyFits(body.protoMesh(),skeleton)) return;
  if(npc)
    setTextureOwner(npc->position(),!npc->isPlayer());
  clearPhysicalPose();
  attach.clear();
  if(auto p = body.protoMesh()) {
    for(auto& att:p->attach) {
      if(!att.hasNode) {
        auto view = world.addAtachView(att,version);
        setSlotAttachment(std::move(view),att.name);
        }
      }
    syncAttaches();
    }
  view = std::move(body);
  refreshBounds();
  addTextureOwner(view);
  view.setAsGhost(hnpcFlagGhost);
  view.setFatness(npc==nullptr ? 0 : npc->fatness());
  showWetness();
  const bool rigChanged = bindBodyRig();
  pushBodyPose();
  if(aux && aux->hnpcVisual)
    aux->hnpcVisual->setMesh(&view,bodySkin());
  fitHitZones();
  updateHelmetHairVisibility();
  if(rigChanged)
    syncAttaches();  // the head and the hands: from the rig's sockets or back on Gothic's nodes
  if(npc!=nullptr && LoadProbe::enabled() && view.protoMesh()!=nullptr) {
    static std::once_flag first;
    std::call_once(first,[] {
      Tempest::Log::i("[loadprobe-ready] name=npc_body t_ms=",LoadProbe::msSince(LoadProbe::origin()));
      });
    }
  }

void MdlVisual::updateHelmetHairVisibility() {
  std::vector<Matrix4x4> rigBind;
  size_t                 rigCount = 0;
  if(bodyRig!=nullptr && skeleton!=nullptr)
    skinOf(skeleton->tr.data(),skeleton->tr.size(),rigBind,rigCount);
  helmetHidesHair = HairHelmet::enabled() &&
                    HairHelmet::bodyCoversHead(view.protoMesh(),skeleton,bodyRig,rigBind.data(),rigCount);
  if(groomRig) {
    if(!groomRig->hairV2.view.isEmpty())
      groomRig->hairV2.view.setScalpHidden(helmetHidesHair);
    if(!groomRig->groom.view.isEmpty())
      groomRig->groom.view.setVisible(!helmetHidesHair);
    }
  if(const auto* hm = headMesh())
    head.view.setHeadPartVisible(*hm,"hair",!helmetHidesHair);
  }

void MdlVisual::collectHitZoneShapes(std::vector<HitZones::Shape>& shape,
                                     std::vector<std::vector<Vec3>>& byNode,
                                     bool zeroHands) const {
  shape.clear();
  byNode.clear();
  // the zones as thick as the body is: its mesh by bone, its parts on the bones of their names, the head's
  // mesh on its bone
  // a body on its render rig: the points of a rig bone go to its Gothic node (RenderRig::sourceOf), from the rig posed
  // as Gothic's bind pose into that node's bind frame; the zones stay Gothic's
  std::vector<Matrix4x4> rigBind;
  size_t                 rigCount = 0;
  if(auto p = view.protoMesh(); p!=nullptr && bodyRig!=nullptr && skeleton!=nullptr) {
    if(zeroHands) {
      rigBind.resize(bodyRig->bones());
      rigCount = bodyRig->solve(skeleton->tr.data(),skeleton->tr.size(),rigBind.data(),RenderRig::Hands{})
                 ? rigBind.size() : size_t(0);
      } else {
      skinOf(skeleton->tr.data(),skeleton->tr.size(),rigBind,rigCount);
      }
    byNode.resize(skeleton->tr.size());
    for(size_t r=0; r<p->nodePoints.size() && r<rigCount; ++r) {
      const size_t node = bodyRig->sourceOf(r);
      if(node>=byNode.size())
        continue;
      auto toNode = skeleton->tr[node];
      toNode.inverse();
      toNode.mul(rigBind[r]);
      for(auto pt:p->nodePoints[r]) {
        toNode.project(pt);
        byNode[node].push_back(pt);
        }
      }
    }
  if(auto p = view.protoMesh()) {
    shape.push_back({bodyRig!=nullptr && skeleton!=nullptr ? &byNode : &p->nodePoints,size_t(-1),nullptr});
    for(size_t i=0; skeleton!=nullptr && i<p->attach.size() && i<p->attachPoints.size(); ++i)
      if(!p->attach[i].hasNode)
        shape.push_back({nullptr,skeleton->findNode(p->attach[i].name),&p->attachPoints[i]});
    }
  if(auto p = head.view.protoMesh(); p!=nullptr && skeleton!=nullptr)
    shape.push_back({nullptr,skeleton->BIP01_HEAD,&p->points});
  }

void MdlVisual::fitHitZones() {
  if(!HitZones::isFitEnabled() || skeleton==nullptr || !hitZones.isValid()) {
    hitZones.clearFit();
    return;
    }

  const auto* bodyProto = view.protoMesh();
  const auto* headProto = head.view.protoMesh();
  bool defaultHands = (bodyRig==nullptr);
  if(!defaultHands) {
    const auto& rc = skInst->reachIk();
    defaultHands = (rigHold<=0.f && rigWorld<=0.f &&
                    rc.weight(0)<=0.f && rc.weight(1)<=0.f &&
                    rc.openHandWeight(0)<=0.f && rc.openHandWeight(1)<=0.f);
    }

  if(defaultHands) {
    if(bodyProto==nullptr && headProto==nullptr) {
      hitZones.clearFit();
      return;
      }
    const Skeleton::HitZonesFitKey key{
      bodyProto!=nullptr ? bodyProto->cacheId() : uint64_t(0),
      headProto!=nullptr ? headProto->cacheId() : uint64_t(0),
      (bodyProto!=nullptr && bodyRig!=nullptr) ? bodyRig->cacheId() : uint64_t(0)
      };
    auto cached = skeleton->hitZonesFitCache().getOrBuild<HitZones::FittedRadii>(
      key,
      [this](size_t& bytes) {
        std::vector<HitZones::Shape>   shape;
        std::vector<std::vector<Vec3>> byNode;
        collectHitZoneShapes(shape,byNode,true);
        return hitZones.buildFit(shape,bytes);
        });
    hitZones.applyFit(std::move(cached));
    return;
    }

  std::vector<HitZones::Shape>   shape;
  std::vector<std::vector<Vec3>> byNode;
  collectHitZoneShapes(shape,byNode,false);
  hitZones.fit(shape);
  }



void MdlVisual::setFatness(float fatness) {
  view.setFatness(fatness);
  head.view.setFatness(fatness);
  for(auto& i:attach)
    i.view.setFatness(fatness);
  }



void MdlVisual::setObjMatrix(const Tempest::Matrix4x4 &m, bool syncAttach) {
  FrameProfile::Scope timing(FrameProfile::Zone::PaletteCpu,FrameProfile::actorContext());
  pos = m;
  skInst->setObjectMatrix(m,syncAttach);
  if(syncAttach && groomRig)
    groomRig->hybridLegacyBaseTr.clear();
  if(auto* xp = xsomaPose(); xp!=nullptr && xp->isActive())
    xp->setObjectMatrix(m,syncAttach);
  pushBodyPose();
  if(syncAttach || skeleton==nullptr)
    syncAttaches();
  }

float MdlVisual::setTextureOwner(const Vec3& position, bool spatial) {
  if(textureOwnerKnown && textureOwnerSpatial==spatial) {
    if(!spatial)
      return std::numeric_limits<float>::infinity();
    textureOwnerLast=position;
    const auto d=position-textureOwnerPosition;
    const float moved=d.x*d.x+d.y*d.y+d.z*d.z;
    if(moved<=textureOwnerReach*textureOwnerReach)
      return textureOwnerReach-std::sqrt(moved);
    }
  textureOwnerKnown=true;
  textureOwnerSpatial=spatial;
  textureOwnerPosition=position;
  textureOwnerLast=position;
  float reach=view.setTextureOwner(position,spatial);
  reach=std::min(reach,head.view.setTextureOwner(position,spatial));
  if(groomRig)
    reach=std::min(reach,groomRig->groom.view.setTextureOwner(position,spatial));
  for(auto* slot:{&sword,&shield,&bow})
    if(slot->view)
      reach=std::min(reach,slot->view->setTextureOwner(position,spatial));
  for(auto& slot:attach)
    reach=std::min(reach,slot.view.setTextureOwner(position,spatial));
  if(quiverState)
    reach=std::min(reach,quiverState->quiv.setTextureOwner(position,spatial));
  if(aux) {
    auto& a = *aux;
    for(auto* slot:{&a.ammunition,&a.stateItm})
      if(slot->view)
        reach=std::min(reach,slot->view->setTextureOwner(position,spatial));
    for(auto& slot:a.item)
      reach=std::min(reach,slot.view.setTextureOwner(position,spatial));
    for(auto& pin:a.stuckArrows)
      reach=std::min(reach,pin.view.setTextureOwner(position,spatial));
    if(a.torch.view)
      reach=std::min(reach,a.torch.view->setTextureOwner(position,spatial));
    }
  textureOwnerReach=reach;
  return reach;
  }

bool MdlVisual::minSkinnedVertex(float fatness,Vec3& point) const {
  const auto* mesh=view.protoMesh();
  if(mesh==nullptr)
    return false;
  size_t count = 0;
  const auto* bones = skinPalette(count);
  return mesh->minSkinnedVertex(bones,count,pos,fatness,point);
  }

void MdlVisual::setHeadRotation(float dx, float dz) {
  skInst->setHeadRotation(dx,dz);
  syncAttaches(head);
  if(groomRig) {
    syncAttaches(groomRig->groom);
    syncAttaches(groomRig->hairV2);
    }
  }

Vec2 MdlVisual::headRotation() const {
  return skInst->headRotation();
  }



Vec3 MdlVisual::mapBone(const size_t boneId) const {
  Pose&  pose = *skInst;
  if(boneId==size_t(-1))
    return {pos.at(3,0), pos.at(3,1), pos.at(3,2)};

  auto mat = pose.bone(boneId);
  return {mat.at(3,0), mat.at(3,1), mat.at(3,2)};
  }

Vec3 MdlVisual::mapWeaponBone() const {
  if(fgtMode==WeaponState::Bow || fgtMode==WeaponState::CBow)
    return mapBone(aux ? aux->ammunition.boneId : size_t(-1));
  if(fgtMode==WeaponState::Mage && skeleton!=nullptr)
    return mapBone(rightHandBoneId);
  return {pos.at(3,0), pos.at(3,1), pos.at(3,2)};
  }



HitZones::Zone MdlVisual::rayHitZone(const Vec3& from, const Vec3& to, float& t, size_t* bone) const {
  if(bone!=nullptr)
    *bone=size_t(-1);
  if(!hitZones.isValid()) {
    // no bones to tell: its box was hit, somewhere at its middle
    const Vec3 way = to-from;
    t = std::clamp(Vec3::dotProduct(Vec3(pos.at(3,0),pos.at(3,1),pos.at(3,2))-from,Vec3::normalize(way)),0.f,way.length());
    return HitZones::Body;
    }
  const Vec3 sx    = Vec3(pos.at(0,0),pos.at(0,1),pos.at(0,2));
  const float scale = sx.length();
  return hitZones.rayTest(skInst->transform(),skInst->boneCount(),scale>0.f ? scale : 1.f,from,to,t,bone);
  }

bool MdlVisual::hitZoneCenter(HitZones::Zone z, Vec3& at) const {
  return hitZones.center(skInst->transform(),skInst->boneCount(),z,at);
  }



Vec3 MdlVisual::mapHeadBone() const {
  if(skeleton==nullptr || skeleton->BIP01_HEAD==size_t(-1))
    return {pos.at(3,0), pos.at(3,1)+180, pos.at(3,2)};
  return mapBone(skeleton->BIP01_HEAD);
  }



Tempest::Vec3 MdlVisual::displayPosition() const {
  if(skeleton!=nullptr)
    return {0,skeleton->colisionHeight()*1.6f,0};
  return {0.f,190.f,0.f};
  }

float MdlVisual::viewDirection() const {
  auto p = pos;
  if(nullptr!=skeleton && rootBoneId!=size_t(-1))
    p = pose().bone(rootBoneId);
  float rx = p.at(2,0);
  float rz = p.at(2,2);
  return float(std::atan2(rz,rx)) * 180.f / float(M_PI) - 90.f;
  }



void MdlVisual::refreshBounds() {
  auto b = view.bounds();
  if(!head.view.isEmpty())
    b.assign(b,head.view.bounds());
  cachedBounds = b;
  ++cachedBoundsVersion;
  }



const Skeleton* MdlVisual::visualSkeleton() const {
  return skeleton;
  }

std::string_view MdlVisual::visualSkeletonScheme() const {
  if(skeleton==nullptr)
    return "";
  auto ret = skeleton->name();
  auto end = ret.find_first_of("._");
  return ret.substr(0, end);
  }
