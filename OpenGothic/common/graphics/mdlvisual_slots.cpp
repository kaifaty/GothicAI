#include "mdlvisual.h"
#include "mdlvisual_internal.h"
#include "gameservices.h"
#include "objvisual.h"
#include "worldchunksruntime.h"

#include "graphics/hair/hairphysics.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/skeleton.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <algorithm>
#include <cmath>

using namespace Tempest;
using namespace MdlVisualInternal;

void MdlVisual::setSlotAttachment(MeshObjects::Mesh&& itm, std::string_view bone) {
  addTextureOwner(itm);
  if(skeleton==nullptr) {
    if(itm.isEmpty())
      return;
    MeshAttach slt;
    slt.boneId = size_t(-1);
    slt.view   = std::move(itm);
    attach.push_back(std::move(slt));
    syncAttaches();
    return;
    }
  if(bone.empty())
    return;

  size_t id = skeleton->findNode(bone);
  if(id==size_t(-1))
    return;

  for(auto& i:attach) {
    if(i.boneId==id) {
      i.view=std::move(itm);
      syncAttaches();
      return;
      }
    }

  MeshAttach slt;
  slt.bone = skeleton->nodes[id].name;
  bind(slt,std::move(itm),slt.bone);
  attach.push_back(std::move(slt));
  }

void MdlVisual::setSword(ItemView&& s) {
  bind(sword,std::move(s),"ZS_RIGHTHAND");
  }

void MdlVisual::setRangedWeapon(ItemView&& b) {
  bind(bow,std::move(b),"ZS_BOW");
  }

void MdlVisual::setShield(ItemView&& s) {
  bind(shield,std::move(s),"ZS_SHIELD");
  }

void MdlVisual::setAmmoItem(ItemView&& a, std::string_view bone) {
  bind(ammunition,std::move(a),bone);
  }

void MdlVisual::dropAmmo() {
  ammunition.view.reset();
  }

void MdlVisual::setMagicWeapon(Effect&& spell, World& owner) {
  if(pfx) {
    auto n = std::move(*pfx);
    pfx.reset();
    n.setLooped(false);
    n.setActive(false);
    startEffect(owner,std::move(n),0,true);
    }

  if(!spell.isEmpty()) {
    pfx = std::make_unique<Effect>(std::move(spell));
    pfx->setLooped(true);
    pfx->setPhysicsDisable();
    if(skeleton!=nullptr)
      pfx->bindAttaches(*skInst,*skeleton);
    }
  }

void MdlVisual::setMagicWeaponKey(World& owner, SpellFxKey key, int32_t keyLvl) {
  if(pfx)
    pfx->setKey(owner,key,keyLvl);
  }

void MdlVisual::setSlotItem(ItemView&& itm, std::string_view bone) {
  addTextureOwner(itm);
  if(bone.empty() || skeleton==nullptr)
    return;

  size_t id = skeleton->findNode(bone);
  if(id==size_t(-1))
    return;

  // HACK: light dragon hunter armour
  if(id==head.boneId && !head.view.isEmpty())
    return;

  for(auto& i:item) {
    if(i.boneId==id) {
      if(bodyDetached)
        itm.release();
      i.view=std::move(itm);
      syncAttaches();
      return;
      }
    }

  ItemAttach slt;
  slt.bone = skeleton->nodes[id].name;
  if(bodyDetached)
    itm.release();
  bind(slt,std::move(itm),slt.bone);
  item.push_back(std::move(slt));
  syncAttaches();
  }

void MdlVisual::setStateItem(ItemView&& a, std::string_view bone) {
  bind(stateItm,std::move(a),bone);
  syncAttaches();
  }

void MdlVisual::clearSlotItem(std::string_view bone) {
  size_t id = skeleton==nullptr ? size_t(-1) : skeleton->findNode(bone);

  for(size_t i=0;i<item.size();++i) {
    if(id==size_t(-1) || item[i].boneId==id) {
      item[i] = std::move(item.back());
      item.pop_back();
      syncAttaches();
      return;
      }
    }
  }

bool MdlVisual::setFightMode(asset::MdsFightMode mode) {
  WeaponState f = WeaponState::NoWeapon;

  switch(mode) {
    case asset::MdsFightMode::INVALID:
      return false;
    case asset::MdsFightMode::NONE:
      f=WeaponState::NoWeapon;
      break;
    case asset::MdsFightMode::FIST:
      f=WeaponState::Fist;
      break;
    case asset::MdsFightMode::SINGLE_HANDED:
      f=WeaponState::W1H;
      break;
    case asset::MdsFightMode::DUAL_HANDED:
      f=WeaponState::W2H;
      break;
    case asset::MdsFightMode::BOW:
      f=WeaponState::Bow;
      break;
    case asset::MdsFightMode::CROSSBOW:
      f=WeaponState::CBow;
      break;
    case asset::MdsFightMode::MAGIC:
      f=WeaponState::Mage;
      break;
    }

  return setToFightMode(f,true);
  }

void MdlVisual::dropWeapon(Npc& npc) {
  auto* att  = &sword;
  auto& pose = *skInst;

  if(fgtMode!=WeaponState::W1H && fgtMode!=WeaponState::W2H &&
     fgtMode!=WeaponState::Bow && fgtMode!=WeaponState::CBow)
    return;

  auto p = pos;
  if(att->boneId<pose.boneCount())
    p = pose.bone(att->boneId);

  Item* itm = nullptr;
  if(fgtMode==WeaponState::W1H || fgtMode==WeaponState::W2H)
    itm = npc.currentMeleeWeapon(); else
    itm = npc.currentRangedWeapon();

  if(itm==nullptr)
    return;

  auto it = npc.world().addItemDyn(itm->clsId(),p,npc.instanceSymbol());
  it->setCount(1);

  npc.delItem(itm->clsId(),1);
  }

void MdlVisual::dropShield(Npc& npc) {
  auto* att  = &sword;
  auto&       pose = *skInst;

  if(fgtMode!=WeaponState::W1H && fgtMode!=WeaponState::W2H)
    return;

  auto p = pos;
  if(att->boneId<pose.boneCount())
    p = pose.bone(att->boneId);

  Item* itm = npc.currentShield();
  if(itm==nullptr)
    return;

  auto it = npc.world().addItemDyn(itm->clsId(),p,npc.instanceSymbol());
  it->setCount(1);

  npc.delItem(itm->clsId(),1);
  }

void MdlVisual::startEffect(World& owner, Effect&& vfx, int32_t slot, bool noSlot, bool untilStop) {
  uint64_t timeUntil = vfx.effectPrefferedTime();
  if(timeUntil!=0)
    timeUntil+=owner.tickCount();

  if(skeleton==nullptr)
    return;

  vfx.setMesh(&view,bodySkin());
  vfx.setBullet(nullptr,owner);

  for(auto& i:effects) {
    if(i.id==slot && !i.noSlot) {
      i.timeUntil = timeUntil;
      i.untilStop = untilStop;
      i.view = std::move(vfx);
      i.view.bindAttaches(*skInst,*skeleton);
      syncAttaches();
      return;
      }
    }

  PfxSlot slt;
  slt.id        = slot;
  slt.timeUntil = timeUntil;
  slt.noSlot    = noSlot;
  slt.untilStop = untilStop;
  slt.view      = std::move(vfx);
  slt.view.bindAttaches(*skInst,*skeleton);
  effects.push_back(std::move(slt));
  syncAttaches();
  }

void MdlVisual::stopEffect(const VisualFx& vfx) {
  for(size_t i=0;i<effects.size();++i) {
    if(effects[i].view.is(vfx)) {
      effects[i] = std::move(effects.back());
      effects.pop_back();
      syncAttaches();
      return;
      }
    }
  }

void MdlVisual::stopEffect(int32_t slot) {
  for(size_t i=0;i<effects.size();++i) {
    if(effects[i].id==slot) {
      effects[i] = std::move(effects.back());
      effects.pop_back();
      syncAttaches();
      return;
      }
    }
  }

void MdlVisual::stopLoopedEffects() {
  const auto end = std::remove_if(effects.begin(),effects.end(),[](const PfxSlot& i) { return i.untilStop; });
  if(end==effects.end())
    return;
  effects.erase(end,effects.end());
  syncAttaches();
  }

void MdlVisual::setNpcEffect(World& owner, Npc& npc, std::string_view s, NpcFlag flags) {
  if(hnpcVisualName!=s) {
    hnpcVisualName = s;
    auto vfx = GameServices::inst().loadVisualFx(s);
    if(vfx==nullptr) {
      hnpcVisual.reset();
      return;
      }
    hnpcVisual = std::make_unique<Effect>(*vfx,owner,npc,SpellFxKey::Count);
    if(skeleton!=nullptr)
      hnpcVisual->bindAttaches(*skInst,*skeleton);
    hnpcVisual->setActive(true);
    hnpcVisual->setLooped(true);
    hnpcVisual->setMesh(&view,bodySkin());
    }

  const bool nextGhost = (flags & NpcFlag::GHOST);
  if(hnpcFlagGhost!=nextGhost) {
    hnpcFlagGhost=nextGhost;
    view.setAsGhost(hnpcFlagGhost);
    head.view.setAsGhost(hnpcFlagGhost);
    if(groomRig) {
      groomRig->groom.view.setAsGhost(hnpcFlagGhost);
      groomRig->hairV2.view.setAsGhost(hnpcFlagGhost);
      }
    for(auto& i:attach)
      i.view.setAsGhost(hnpcFlagGhost);
    }
  }

void MdlVisual::emitBlockEffect(Npc& dest, Npc& source) {
  auto& world = source.world();

  auto& pose  = *skInst;
  auto  p     = pos;
  if(sword.boneId<pose.boneCount())
    p = pose.bone(sword.boneId);

  auto src = source.inventory().activeWeapon();
  auto dst = dest  .inventory().activeWeapon();

  if(src==nullptr || dst==nullptr)
    return;

  auto s = world.addWeaponBlkEffect(ItemMaterial(src->handle().material),ItemMaterial(dst->handle().material),p);
  s.play();
  }

bool MdlVisual::setToFightMode(const WeaponState f, bool fromAnimation) {
  if(f==fgtMode)
    return false;
  fgtMode = f;
  skInst->recordLogicalWeapon(f,fromAnimation);
  return true;
  }

void MdlVisual::updateWeaponSkeleton(const Item* weapon, const Item* range) {
  auto st = fgtMode;
  if(st==WeaponState::W1H || st==WeaponState::W2H){
    bind(sword, "ZS_RIGHTHAND");
    } else {
    bool twoHands = weapon!=nullptr && weapon->is2H();
    bind(sword,twoHands ? "ZS_LONGSWORD" : "ZS_SWORD");
    }

  if(st==WeaponState::Bow || st==WeaponState::CBow){
    if(st==WeaponState::Bow)
      bind(bow,"ZS_LEFTHAND"); else
      bind(bow,"ZS_RIGHTHAND");
    } else {
    bool cbow  = range!=nullptr && range->isCrossbow();
    bind(bow,cbow ? "ZS_CROSSBOW" : "ZS_BOW");
    }

  bind(shield, st==WeaponState::W1H ? "ZS_LEFTARM" : "ZS_SHIELD");

  if(pfx)
    pfx->setActive(st==WeaponState::Mage);
  syncAttaches();
  }

void MdlVisual::setTorch(bool t, World& owner) {
  if(!t) {
    torch.view.reset();
    return;
    }
  size_t torchId = owner.rules().findSymbolIndex("ItLsTorchburning");
  if(torchId==size_t(-1))
    return;

  auto hitem = owner.rules().createItem(torchId);
  const auto* residency=owner.chunkResidency();
  Resources::TextureLoadScope textureLoadScope(textureOwnerKnown && textureOwnerSpatial && residency &&
      residency->textureDistance(ChunkId::fromPosition(textureOwnerPosition.x,textureOwnerPosition.z))>2);
  torch.view.reset(new ObjVisual());
  torch.view->setVisual(*hitem,owner,false);
  addTextureOwner(*torch.view);
  torch.boneId = leftHandBoneId;

  auto& pose = *skInst;
  auto  p    = pos;
  if(torch.boneId<pose.boneCount())
    p = attachMatrix(torch.boneId);
  torch.view->setObjMatrix(p);
  }

bool MdlVisual::isUsingTorch() const {
  return torch.view!=nullptr;
  }


void MdlVisual::bind(MeshAttach& slot, MeshObjects::Mesh&& itm, std::string_view bone) {
  slot.boneId = skeleton==nullptr ? size_t(-1) : skeleton->findNode(bone);
  slot.view   = std::move(itm);
  addTextureOwner(slot.view);
  slot.bone   = bone;
  if(&slot==&head)
    refreshBounds();
  // sync?
  }

void MdlVisual::bind(ItemAttach& slot, ItemView&& itm, std::string_view bone) {
  slot.boneId = skeleton==nullptr ? size_t(-1) : skeleton->findNode(bone);
  slot.view   = std::move(itm);
  addTextureOwner(slot.view);
  slot.bone   = bone;
  }

void MdlVisual::bind(LazyItemAttach& slot, ItemView&& itm, std::string_view bone) {
  slot.boneId = skeleton==nullptr ? size_t(-1) : skeleton->findNode(bone);
  if(itm.isEmpty()) {
    slot.view.reset();
    } else {
    if(!slot.view)
      slot.view = std::make_unique<ItemView>(std::move(itm)); else
      *slot.view = std::move(itm);
    addTextureOwner(*slot.view);
    }
  slot.bone   = bone;
  }

void MdlVisual::bind(LazyItemAttach& slot, std::string_view bone) {
  slot.boneId = skeleton==nullptr ? size_t(-1) : skeleton->findNode(bone);
  slot.bone   = bone;
  }

void MdlVisual::bind(PfxAttach& slot, Effect&& itm, std::string_view bone) {
  slot.boneId = skeleton==nullptr ? size_t(-1) : skeleton->findNode(bone);
  slot.view   = std::move(itm);
  slot.bone   = bone;
  // sync?
  }



void MdlVisual::rebindAttaches(const Skeleton& to) {
  rebindAttaches(head,to);
  if(groomRig) {
    rebindAttaches(groomRig->groom,to);
    rebindAttaches(groomRig->hairV2,to);
    }
  for(auto i:{&sword,&bow,&ammunition,&stateItm})
    rebindAttaches(*i,to);
  for(auto& i:item)
    rebindAttaches(i,to);
  for(auto& i:attach)
    rebindAttaches(i,to);
  for(auto& i:effects)
    i.view.bindAttaches(*skInst,to);
  if(pfx)
    pfx->bindAttaches(*skInst,to);
  if(hnpcVisual)
    hnpcVisual->bindAttaches(*skInst,to);
  if(quiverState)
    quiverState->quiv.rebind(to);
  }



void MdlVisual::rebindAttaches(LazyItemAttach& mesh, const Skeleton& to) {
  if(mesh.bone.empty())
    mesh.boneId = size_t(-1); else
    mesh.boneId = to.findNode(mesh.bone);
  }

void MdlVisual::syncAttaches() {
  const auto headMatFor = [&](size_t boneId) {
    auto p = boneId<skInst->boneCount() ? attachMatrix(boneId) : pos;
    return headMesh()!=nullptr ? uniformHeadFrame(p) : p;
    };
  if(!head.view.isEmpty())
    head.view.setObjMatrix(headMatFor(head.boneId));
  if(groomRig) {
    if(!groomRig->groom.view.isEmpty())
      groomRig->groom.view.setObjMatrix(headMatFor(groomRig->groom.boneId));
    if(!groomRig->hairV2.view.isEmpty())
      groomRig->hairV2.view.setObjMatrix(headMatFor(groomRig->hairV2.boneId));
    if(!groomRig->hairV2.view.isEmpty() && groomRig->hairV2.view.hasGuides() && skeleton!=nullptr && skInst!=nullptr) {
      const auto headMat = headMatFor(groomRig->hairV2.boneId);
      HairCapsuleGpu caps[HairSimParamsGpu::MaxCapsules];
      const uint32_t nCaps = HairPhysics::buildCapsules(
          skeleton->skeletonProfile(),
          [&](size_t id) { return id<skInst->boneCount() ? renderedBone(id) : pos; },
          headMat, Tempest::Vec3(0.f, 2.f, 0.f), 0.f, 0.f, caps);
      groomRig->hairV2.view.setPhysicsCapsules(caps, nCaps);
      }
    }
  // an item's effect goes with its mesh (graphics/itemview)
  for(auto i:{&sword,&shield,&bow,&ammunition,&stateItm})
    syncAttaches(*i);
  for(auto& i:item)
    syncAttaches(i);
  for(auto& i:attach)
    syncAttaches(i);
  for(auto& pin:stuckArrows)
    pin.view.setObjMatrix(renderedBone(pin.bone)*pin.local);
  if(quiverState && quiverState->quiv.isShown() && quiverState->quiv.bone()<skInst->boneCount()) {
    auto& q = quiverState->quiv;
    q.sync(renderedBone(q.bone()),
           renderedBone(q.spineBone()<skInst->boneCount() ? q.spineBone() : q.bone()));
    }
  for(auto& i:effects) {
    i.view.setObjMatrix(pos);
    // i.view.setTarget(targetPos);
    }
  if(pfx && !pfx->isEmpty())
    pfx->setObjMatrix(pos);
  if(hnpcVisual && !hnpcVisual->isEmpty())
    hnpcVisual->setObjMatrix(pos);
  if(torch.view!=nullptr) {
    auto& pose = *skInst;
    auto  p    = pos;
    if(torch.boneId<pose.boneCount())
      p = attachMatrix(torch.boneId);
    torch.view->setObjMatrix(p);
    }
  }


void MdlVisual::syncAttaches(LazyItemAttach& att) {
  if(!att.view || att.view->isEmpty())
    return;
  auto& pose = *skInst;
  auto  p    = pos;
  if(att.boneId<pose.boneCount())
    p = attachMatrix(att.boneId);
  att.view->setObjMatrix(p);
  }
