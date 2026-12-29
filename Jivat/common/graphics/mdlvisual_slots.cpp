#include "mdlvisual.h"
#include "game/gamerules.h"
#include "resources.h"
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
  if(!aux && a.isEmpty() && bone.empty())
    return;
  bind(ensureAux().ammunition,std::move(a),bone);
  if(aux->ammunition.isEmpty() && aux->ammunition.bone.empty() && aux->ammunition.boneId==size_t(-1))
    pruneAuxIfUnused();
  }

void MdlVisual::dropAmmo() {
  if(!aux)
    return;
  aux->ammunition.view.reset();
  pruneAuxIfUnused();
  }

bool MdlVisual::hasAmmoShown() const {
  return aux && !aux->ammunition.isEmpty();
  }

void MdlVisual::setMagicWeapon(Effect&& spell, World& owner) {
  if(aux && aux->pfx) {
    auto n = std::move(*aux->pfx);
    aux->pfx.reset();
    n.setLooped(false);
    n.setActive(false);
    startEffect(owner,std::move(n),0,true);
    }

  if(!spell.isEmpty()) {
    auto& a = ensureAux();
    a.pfx = std::make_unique<Effect>(std::move(spell));
    a.pfx->setLooped(true);
    a.pfx->setPhysicsDisable();
    if(skeleton!=nullptr)
      a.pfx->bindAttaches(*skInst,*skeleton);
    } else {
    pruneAuxIfUnused();
    }
  }

void MdlVisual::setMagicWeaponKey(World& owner, SpellFxKey key, int32_t keyLvl) {
  if(aux && aux->pfx)
    aux->pfx->setKey(owner,key,keyLvl);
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

  auto& items = ensureAux().item;
  for(auto& i:items) {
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
  items.push_back(std::move(slt));
  syncAttaches();
  }

void MdlVisual::setStateItem(ItemView&& a, std::string_view bone) {
  if(!aux && a.isEmpty() && bone.empty()) {
    syncAttaches();
    return;
    }
  bind(ensureAux().stateItm,std::move(a),bone);
  if(aux->stateItm.isEmpty() && aux->stateItm.bone.empty() && aux->stateItm.boneId==size_t(-1))
    pruneAuxIfUnused();
  syncAttaches();
  }

void MdlVisual::clearSlotItem(std::string_view bone) {
  if(!aux || aux->item.empty())
    return;
  size_t id = skeleton==nullptr ? size_t(-1) : skeleton->findNode(bone);

  auto& items = aux->item;
  for(size_t i=0;i<items.size();++i) {
    if(id==size_t(-1) || items[i].boneId==id) {
      items[i] = std::move(items.back());
      items.pop_back();
      if(items.empty())
        pruneAuxIfUnused();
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

  auto& effects = ensureAux().effects;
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

  AuxVisualState::PfxSlot slt;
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
  if(!aux || aux->effects.empty())
    return;
  auto& effects = aux->effects;
  for(size_t i=0;i<effects.size();++i) {
    if(effects[i].view.is(vfx)) {
      effects[i] = std::move(effects.back());
      effects.pop_back();
      if(effects.empty())
        pruneAuxIfUnused();
      syncAttaches();
      return;
      }
    }
  }

void MdlVisual::stopEffect(int32_t slot) {
  if(!aux || aux->effects.empty())
    return;
  auto& effects = aux->effects;
  for(size_t i=0;i<effects.size();++i) {
    if(effects[i].id==slot) {
      effects[i] = std::move(effects.back());
      effects.pop_back();
      if(effects.empty())
        pruneAuxIfUnused();
      syncAttaches();
      return;
      }
    }
  }

void MdlVisual::stopLoopedEffects() {
  if(!aux || aux->effects.empty())
    return;
  auto& effects = aux->effects;
  const auto end = std::remove_if(effects.begin(),effects.end(),[](const AuxVisualState::PfxSlot& i) { return i.untilStop; });
  if(end==effects.end())
    return;
  effects.erase(end,effects.end());
  if(effects.empty())
    pruneAuxIfUnused();
  syncAttaches();
  }

void MdlVisual::setMutedPfx(std::string_view name) {
  if(name.empty()) {
    if(aux) {
      aux->muted = {};
      pruneAuxIfUnused();
      }
    return;
    }
  ensureAux().muted = name;
  }

std::string_view MdlVisual::mutedPfx() const {
  return aux ? aux->muted : std::string_view{};
  }

bool MdlVisual::npcEffectUnchanged(std::string_view s, bool ghost) const {
  const std::string_view cur = aux ? std::string_view(aux->hnpcVisualName) : std::string_view{};
  return cur==s && hnpcFlagGhost==ghost;
  }

void MdlVisual::setNpcEffect(World& owner, Npc& npc, std::string_view s, NpcFlag flags) {
  const std::string_view curName = aux ? std::string_view(aux->hnpcVisualName) : std::string_view{};
  if(curName!=s) {
    if(s.empty()) {
      if(aux) {
        aux->hnpcVisualName.clear();
        aux->hnpcVisual.reset();
        pruneAuxIfUnused();
        }
      return;
      }
    auto& a = ensureAux();
    a.hnpcVisualName = s;
    auto vfx = GameServices::inst().loadVisualFx(s);
    if(vfx==nullptr) {
      a.hnpcVisual.reset();
      return;
      }
    a.hnpcVisual = std::make_unique<Effect>(*vfx,owner,npc,SpellFxKey::Count);
    if(skeleton!=nullptr)
      a.hnpcVisual->bindAttaches(*skInst,*skeleton);
    a.hnpcVisual->setActive(true);
    a.hnpcVisual->setLooped(true);
    a.hnpcVisual->setMesh(&view,bodySkin());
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

  if(aux && aux->pfx)
    aux->pfx->setActive(st==WeaponState::Mage);
  syncAttaches();
  }

void MdlVisual::setTorch(bool t, World& owner) {
  if(!t) {
    if(aux) {
      aux->torch.view.reset();
      aux->torch.boneId = size_t(-1);
      pruneAuxIfUnused();
      }
    return;
    }
  size_t torchId = owner.rules().findSymbolIndex("ItLsTorchburning");
  if(torchId==size_t(-1))
    return;

  auto hitem = owner.rules().createItem(torchId);
  const auto* residency=owner.chunkResidency();
  Resources::TextureLoadScope textureLoadScope(textureOwnerKnown && textureOwnerSpatial && residency &&
      residency->textureDistance(ChunkId::fromPosition(textureOwnerPosition.x,textureOwnerPosition.z))>2);
  auto& torch = ensureAux().torch;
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
  return aux && aux->torch.view!=nullptr;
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
  for(auto i:{&sword,&bow})
    rebindAttaches(*i,to);
  for(auto& i:attach)
    rebindAttaches(i,to);
  if(aux) {
    auto& a = *aux;
    for(auto i:{&a.ammunition,&a.stateItm})
      rebindAttaches(*i,to);
    for(auto& i:a.item)
      rebindAttaches(i,to);
    for(auto& i:a.effects)
      i.view.bindAttaches(*skInst,to);
    if(a.pfx)
      a.pfx->bindAttaches(*skInst,to);
    if(a.hnpcVisual)
      a.hnpcVisual->bindAttaches(*skInst,to);
    }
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
  for(auto i:{&sword,&shield,&bow})
    syncAttaches(*i);
  for(auto& i:attach)
    syncAttaches(i);
  if(quiverState && quiverState->quiv.isShown() && quiverState->quiv.bone()<skInst->boneCount()) {
    auto& q = quiverState->quiv;
    q.sync(renderedBone(q.bone()),
           renderedBone(q.spineBone()<skInst->boneCount() ? q.spineBone() : q.bone()));
    }
  if(aux) {
    auto& a = *aux;
    for(auto i:{&a.ammunition,&a.stateItm})
      syncAttaches(*i);
    for(auto& i:a.item)
      syncAttaches(i);
    for(auto& pin:a.stuckArrows)
      pin.view.setObjMatrix(renderedBone(pin.bone)*pin.local);
    for(auto& i:a.effects) {
      i.view.setObjMatrix(pos);
      // i.view.setTarget(targetPos);
      }
    if(a.pfx && !a.pfx->isEmpty())
      a.pfx->setObjMatrix(pos);
    if(a.hnpcVisual && !a.hnpcVisual->isEmpty())
      a.hnpcVisual->setObjMatrix(pos);
    if(a.torch.view!=nullptr) {
      auto& pose = *skInst;
      auto  p    = pos;
      if(a.torch.boneId<pose.boneCount())
        p = attachMatrix(a.torch.boneId);
      a.torch.view->setObjMatrix(p);
      }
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
