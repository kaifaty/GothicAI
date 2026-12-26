#include "npc.h"
#include <algorithm>

#include "game/gamerules.h"
#include "game/herodeed.h"
#include "graphics/mesh/skeleton.h"
#include "settings.h"
#include "game/gamehost.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"
#include "world/benchhooks.h"
#include "utils/string_frm.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/world.h"

using namespace Tempest;

Item* Npc::addItem(const size_t item, size_t count) {
  return invent.addItem(item,count,owner);
  }

Item* Npc::addItem(std::unique_ptr<Item>&& i) {
  return invent.addItem(std::move(i));
  }

Item* Npc::takeItem(Item& item) {
  const bool npcTheft = !isPlayer() && isServerDeed("take_item");
  if(npcTheft && (serverDeedSimulationError()!=nullptr || item.isMission()))
    return nullptr;
  if(npcTheft) {
    const auto current = HeroDeed::capture(*this,"take_item",nullptr,&item);
    const auto& actualOwner = current->owner.npc.empty() ? current->roomOwner.npc : current->owner.npc;
    const std::string_view expectedOwner = serverDeed ? std::string_view(serverDeed->owner) : std::string_view{};
    if(actualOwner!=expectedOwner)
      return nullptr;
    }
  if(interactive()!=nullptr)
    return nullptr;
  if(item.isTorchBurn() && (isUsingTorch() || weaponState()!=WeaponState::NoWeapon))
    return nullptr;

  auto state = bodyStateMasked();
  if(state!=BS_STAND && state!=BS_SNEAK && state!=BS_SWIM && state!=BS_DIVE) {
    return nullptr;
    }

  const auto  dpos = item.midPosition()-centerPosition();
  const auto* sq   = setAnimAngGet(Npc::Anim::ItmGet, Pose::calcAniCombVert(dpos));
  if(sq==nullptr)
    return nullptr;

  const size_t deedCount = serverDeed ? serverDeed->count : 0;
  if(npcTheft && deedCount>0 && deedCount<item.count()) {
    auto deed = HeroDeed::capture(*this,"take_item",nullptr,&item,nullptr,deedCount);
    deed->collectWitnesses(*this,nullptr);
    auto* taken = addItem(item.clsId(),deedCount);
    if(taken==nullptr)
      return nullptr;
    item.setCount(item.count()-deedCount);
    GameHost::inst().emitHeroDeed(*deed);
    implAniWait(uint64_t(animTime(sq)));
    return taken;
    }
  std::unique_ptr<Item> ptr = owner.takeItem(item);
  if(ptr!=nullptr && ptr->isTorchBurn()) {
   if(!toggleTorch())
     return nullptr;
    size_t torchId = owner.rules().findSymbolIndex("ItLsTorch");
    if(torchId!=size_t(-1))
      return nullptr;
    ptr.reset(new Item(owner,torchId,Item::T_Inventory));
    }

  auto it = ptr.get();
  if(it==nullptr)
    return nullptr;

  auto deed = HeroDeed::capture(*this,"take_item",nullptr,it);
  if(deed!=nullptr && !isPlayer())
    deed->collectWitnesses(*this,nullptr);
  it = addItem(std::move(ptr));
  if(isPlayer() && it!=nullptr)
    owner.sendPassivePerc(*this,*this,*it,PERC_ASSESSTHEFT,std::move(deed));
  else if(it!=nullptr && deed!=nullptr)
    GameHost::inst().emitHeroDeed(*deed);

  implAniWait(uint64_t(animTime(sq)));
  return it;
  }

void Npc::onWldItemRemoved(const Item& itm) {
  if(simpleMovement.nativeItem==&itm)
    simpleMovement.nativeItem=nullptr;
  aiQueue.onWldItemRemoved(itm);
  if(aiQueueOverlay)
    aiQueueOverlay->onWldItemRemoved(itm);
  syncWorldItemRefTracking();
  }

void Npc::addItem(size_t id, Interactive &chest, size_t count) {
  auto* item = chest.inventory().getItem(id);
  if(!isPlayer() && isServerDeed("take_item") &&
     (serverDeedSimulationError()!=nullptr || (item!=nullptr && item->isMission())))
    return;
  auto deed = HeroDeed::capture(*this,"take_item",nullptr,item,&chest,
                                std::min(count,chest.inventory().itemCount(id)));
  if(deed!=nullptr && !isPlayer())
    deed->collectWitnesses(*this,nullptr);
  const auto before = invent.itemCount(id);
  Inventory::transfer(invent,chest.inventory(),nullptr,id,count,owner);
  if(deed!=nullptr && invent.itemCount(id)>before) {
    deed->count = invent.itemCount(id)-before;
    if(isPlayer())
      if(auto use = chest.heroUseDeed())
        deed->witnesses = use->witnesses;
    GameHost::inst().emitHeroDeed(*deed);
    }
  }

void Npc::addItem(size_t id, Npc &from, size_t count) {
  Inventory::transfer(invent,from.invent,&from,id,count,owner);
  }

void Npc::moveItem(size_t id, Interactive &to, size_t count) {
  Inventory::transfer(to.inventory(),invent,this,id,count,owner);
  }

void Npc::sellItem(size_t id, Npc &to, size_t count) {
  const size_t currency = owner.rules().goldItemId();
  if(currency==size_t(-1) || id==currency)
    return;
  int32_t price = invent.sellPriceOf(id);
  if(auto* mh = owner.modHost(); mh!=nullptr && mh->hasTradeQuoteHook()) {
    if(const auto* it = invent.getItem(id)) {
      modkit::RealWorldAdapter adapter(owner);
      price = mh->evaluateTradeQuote(adapter, to.entityId(), entityId(), it->uid(), price, false);
      }
    }
  const size_t moved = Inventory::transfer(to.invent,invent,this,id,count,owner);
  if(moved>0 && price>0)
    invent.addItem(currency,size_t(price)*moved,owner);
  }

void Npc::buyItem(size_t id, Npc &from, size_t count) {
  const size_t currency = owner.rules().goldItemId();
  if(currency==size_t(-1) || id==currency)
    return;

  int32_t price = from.invent.buyPriceOf(id);
  if(auto* mh = owner.modHost(); mh!=nullptr && mh->hasTradeQuoteHook()) {
    if(const auto* it = from.invent.getItem(id)) {
      modkit::RealWorldAdapter adapter(owner);
      price = mh->evaluateTradeQuote(adapter, entityId(), from.entityId(), it->uid(), price, true);
      }
    }
  if(price>0 && size_t(price)*count>invent.goldCount()) {
    count = invent.goldCount()/size_t(price);
    }
  if(count==0) {
    owner.rules().printCannotBuyError(*this);
    return;
    }

  const size_t moved = Inventory::transfer(invent,from.invent,nullptr,id,count,owner);
  if(moved==0)
    return;
  if(price>=0)
    invent.delItem(currency,size_t( price)*moved,*this); else
    invent.addItem(currency,size_t(-price)*moved,owner);
  }

void Npc::dropItem(size_t id, size_t count) {
  if(id!=size_t(-1))
    if(auto* stack=invent.getItem(id))
      dropItemByUid(stack->uid(),count);
  }

void Npc::addItemByUid(modkit::ItemUid uid, Interactive& chest, size_t count) {
  auto* item = chest.inventory().findByUid(uid);
  if(item==nullptr)
    return;
  if(!isPlayer() && isServerDeed("take_item") &&
     (serverDeedSimulationError()!=nullptr || item->isMission()))
    return;
  auto deed = HeroDeed::capture(*this,"take_item",nullptr,item,&chest,
                                std::min(count,item->count()));
  if(deed!=nullptr && !isPlayer())
    deed->collectWitnesses(*this,nullptr);
  const size_t moved = Inventory::transferByUid(invent,chest.inventory(),nullptr,uid,count,owner);
  if(deed!=nullptr && moved>0) {
    deed->count = moved;
    if(isPlayer())
      if(auto use = chest.heroUseDeed())
        deed->witnesses = use->witnesses;
    GameHost::inst().emitHeroDeed(*deed);
    }
  }

void Npc::addItemByUid(modkit::ItemUid uid, Npc& from, size_t count) {
  Inventory::transferByUid(invent,from.invent,&from,uid,count,owner);
  }

void Npc::moveItemByUid(modkit::ItemUid uid, Interactive& to, size_t count) {
  Inventory::transferByUid(to.inventory(),invent,this,uid,count,owner);
  }

void Npc::sellItemByUid(modkit::ItemUid uid, Npc& to, size_t count) {
  const size_t currency = owner.rules().goldItemId();
  auto* it = invent.findByUid(uid);
  if(it==nullptr || it->isGold() || currency==size_t(-1))
    return;
  int32_t price = it->sellCost();
  if(auto* mh = owner.modHost(); mh!=nullptr && mh->hasTradeQuoteHook()) {
    modkit::RealWorldAdapter adapter(owner);
    price = mh->evaluateTradeQuote(adapter, to.entityId(), entityId(), uid, price, false);
    }
  const size_t  moved = Inventory::transferByUid(to.invent,invent,this,uid,count,owner);
  if(moved>0 && price>0)
    invent.addItem(currency,size_t(price)*moved,owner);
  }

void Npc::buyItemByUid(modkit::ItemUid uid, Npc& from, size_t count) {
  const size_t currency = owner.rules().goldItemId();
  auto* it = from.invent.findByUid(uid);
  if(it==nullptr || it->isGold() || currency==size_t(-1))
    return;

  int32_t price = it->buyCost();
  if(auto* mh = owner.modHost(); mh!=nullptr && mh->hasTradeQuoteHook()) {
    modkit::RealWorldAdapter adapter(owner);
    price = mh->evaluateTradeQuote(adapter, entityId(), from.entityId(), uid, price, true);
    }
  if(price>0 && size_t(price)*count>invent.goldCount()) {
    count = invent.goldCount()/size_t(price);
    }
  if(count==0) {
    owner.rules().printCannotBuyError(*this);
    return;
    }

  const size_t moved = Inventory::transferByUid(invent,from.invent,nullptr,uid,count,owner);
  if(moved==0)
    return;
  if(price>=0)
    invent.delItem(currency,size_t( price)*moved,*this); else
    invent.addItem(currency,size_t(-price)*moved,owner);
  }

void Npc::dropItemByUid(modkit::ItemUid uid, size_t count) {
  syncDeferredAnimation();
  Item* src = invent.findByUid(uid);
  if(src==nullptr)
    return;
  const size_t cnt = src->count();
  if(count>cnt)
    count = cnt;
  if(count<1)
    return;

  auto sk = visual.visualSkeleton();
  if(sk==nullptr)
    return;

  size_t rightHand = sk->findNode("ZS_RIGHTHAND");
  if(rightHand==size_t(-1))
    return;

  if(!setAnim(Anim::ItmDrop))
    return;

  auto mat = visual.transform();
  if(rightHand<visual.pose().boneCount())
    mat = visual.pose().bone(rightHand);

  const size_t clsId = src->clsId();
  const bool fullStack = (count==cnt);
  auto clonedProps = src->cloneProps();
  auto it = owner.addItemDyn(clsId,mat,npcInstanceSymbol);
  if(it==nullptr)
    return;
  it->setCount(count);
  if(clonedProps!=nullptr)
    it->setProps(*clonedProps);
  if(fullStack)
    it->setUid(uid);
  invent.delItemByUid(uid,count,*this);
  }

void Npc::clearInventory() {
  invent.clear(owner.rules(),*this);
  }

Item* Npc::currentArmor() {
  return invent.currentArmor();
  }

void Npc::autoEquipWeapons() {
  invent.autoEquipWeapons(*this);
  }

Item* Npc::currentMeleeWeapon() {
  return invent.currentMeleeWeapon();
  }

Item* Npc::currentRangedWeapon() {
  return invent.currentRangedWeapon();
  }

Item* Npc::currentShield() {
  return invent.currentShield();
  }

size_t Npc::itemCount(size_t id) const {
  return invent.itemCount(id);
  }

size_t Npc::itemCountByUid(modkit::ItemUid uid) const {
  return invent.countByUid(uid);
  }

Item* Npc::activeWeapon() {
  return invent.activeWeapon();
  }

Item *Npc::getItem(size_t id) {
  return invent.getItem(id);
  }

Item* Npc::getItemByUid(modkit::ItemUid uid) {
  return invent.findByUid(uid);
  }

void Npc::delItem(size_t item, uint32_t amount) {
  invent.delItem(item,amount,*this);
  }

void Npc::delItemByUid(modkit::ItemUid uid, uint32_t amount) {
  invent.delItemByUid(uid,amount,*this);
  }

void Npc::useItem(size_t item) {
  useItem(item,Item::NSLOT,false);
  }

void Npc::useItem(size_t item, uint8_t slotHint, bool force) {
  invent.use(item,*this,slotHint,force);
  }

void Npc::useItemByUid(modkit::ItemUid uid) {
  useItemByUid(uid,Item::NSLOT,false);
  }

void Npc::useItemByUid(modkit::ItemUid uid, uint8_t slotHint, bool force) {
  invent.useByUid(uid,*this,slotHint,force);
  }

bool Npc::hasItemUseAnimation() const {
  const auto& pose = visual.pose();
  for(size_t i=0;i<pose.logicalLayerCount();++i)
    if(pose.logicalLayer(i).state==BS_ITEMINTERACT)
      return true;
  return false;
  }

bool Npc::isUsingItemInHand() const {
  return visual.pose().isUsingItemInHand();
  }

std::string Npc::itemUseInHandAnimation(const Item& item) const {
  const auto& flags = Settings::physicsFlags();
  const auto main = ItmFlags(item.handle().main_flag);
  const bool deferred = ((main & ITM_CAT_POTION) && flags.meleeHealInterrupt) ||
                        ((main & ITM_CAT_FOOD) && flags.foodOverTime);
  if(!flags.meleeUseInHand || !isHuman() || !deferred)
    return {};
  const auto& scheme = item.handle().scheme_name;
  const auto weapon = weaponState();
  const char* stance = weapon==WeaponState::Fist ? "FIST" : weapon==WeaponState::W1H ? "1H" :
                       weapon==WeaponState::W2H ? "2H" : nullptr;
  const char* use = scheme=="POTIONFAST" ? "DRINK" : scheme=="FOOD" ? "EATAPPLE" :
                    scheme=="FOODHUGE" ? "EATBREAD" : scheme=="MEAT" ? "EATMEAT" : nullptr;
  if(stance==nullptr || use==nullptr)
    return {};
  string_frm clip("T_",stance,use);
  return visual.hasAnim(clip) ? std::string(clip.c_str()) : std::string();
  }

bool Npc::startItemUse(const Item& item, bool allowMissing) {
  if(hasItemUseAnimation())
    return false;
  const auto clip = itemUseInHandAnimation(item);
  if(!clip.empty()) {
    const auto bs = bodyStateMasked();
    if(interactive()!=nullptr || (bs!=BS_STAND && bs!=BS_NONE && bs!=BS_WALK && bs!=BS_RUN))
      return false;
    const auto* sq = visual.startAnimAndGet(*this,clip,0,BS_ITEMINTERACT);
    if(sq==nullptr)
      return false;
    if(!isPlayer())
      implAniWait(uint64_t(animTime(sq)));
    if(Bench::isActive()) {
      const auto symbol = owner.rules().symbolName(item.clsId());
      Bench::note(("item use "+std::string(Bench::who(this))+": "+
                      (symbol.empty() ? item.handle().name : std::string(symbol))+" in hand "+sq->name+", layer 21").c_str());
      }
    return true;
    }
  if(Bench::isActive()) {
    const auto& flags = Settings::physicsFlags();
    const auto& scheme = item.handle().scheme_name;
    const auto main = ItmFlags(item.handle().main_flag);
    const auto weapon = weaponState();
    std::string reason = "missing clip";
    if(scheme!="POTIONFAST" && scheme!="FOOD" && scheme!="FOODHUGE" && scheme!="MEAT")
      reason = "scheme "+scheme;
    else if(!flags.meleeUseInHand)
      reason = "melee_use_in_hand=0";
    else if(!isHuman())
      reason = "not human";
    else if(((main & ITM_CAT_POTION) && !flags.meleeHealInterrupt) ||
            ((main & ITM_CAT_FOOD) && !flags.foodOverTime))
      reason = "category effect is immediate";
    else if(weapon!=WeaponState::Fist && weapon!=WeaponState::W1H && weapon!=WeaponState::W2H)
      reason = weapon==WeaponState::Bow ? "bow" : weapon==WeaponState::CBow ? "crossbow" :
               weapon==WeaponState::Mage ? "spell" : "no melee weapon";
    const auto symbol = owner.rules().symbolName(item.clsId());
    Bench::note(("item use "+std::string(Bench::who(this))+": "+
                    (symbol.empty() ? item.handle().name : std::string(symbol))+" holster path: "+reason).c_str());
    }
  return setAnimItem(item.handle().scheme_name,-1,allowMissing);
  }

void Npc::beginItemUseEffect(const Item& item) {
  const auto& flags = Settings::physicsFlags();
  const auto main = ItmFlags(item.handle().main_flag);
  const auto category = (main & ITM_CAT_POTION) ? Healing::Category::Potion :
                        (main & ITM_CAT_FOOD) ? Healing::Category::Food : Healing::Category::Other;
  const bool enabled = (category==Healing::Category::Potion && flags.meleeHealInterrupt) ||
                       (category==Healing::Category::Food && flags.foodOverTime);
  if(!enabled) {
    if(item.handle().on_state[0]!=0)
      owner.rules().invokeItem(this,uint32_t(item.handle().on_state[0]));
    owner.rules().onUseItem(*this,const_cast<Item&>(item));
    return;
    }
  const auto moment = Healing::effectMoment(category,flags.meleeHealInterrupt,flags.foodOverTime,
                                           hasItemUseAnimation());
  const ItemUse use{item.clsId(),owner.tickCount(),category==Healing::Category::Food};
  if(moment==Healing::EffectMoment::Immediate) {
    if(itemUseFood)
      itemUseFood->itemUse = {};
    finishItemUseEffect(use,"immediate");
    return;
    }
  ensureItemUseFood().itemUse = use;
  }

void Npc::finishItemUseEffect(const char* moment) {
  const auto use = itemUseFood ? itemUseFood->itemUse : ItemUse{};
  if(itemUseFood)
    itemUseFood->itemUse = {};
  finishItemUseEffect(use,moment);
  }

void Npc::finishItemUseEffect(ItemUse use, const char* moment) {
  invent.setCurrentItem(0);
  invent.clearSlot(*this,"",false);
  auto* item = invent.getItem(use.item);
  if(item==nullptr) {
    clearSlotItem("");
    if(itemUseFood && itemUseFood->itemUse.item==0 && itemUseFood->foodPool.remaining==0 && !itemUseFood->collectingFood)
      itemUseFood.reset();
    return;
    }
  const auto name = item->handle().name;
  const auto function = uint32_t(item->handle().on_state[0]);
  if(hasActiveFoodPool())
    tickFoodPool();
  const auto hp = attribute(ATR_HITPOINTS), mana = attribute(ATR_MANA);
  const bool collectFood = use.food && Settings::physicsFlags().foodOverTime;
  if(collectFood || itemUseFood) {
    auto& st = ensureItemUseFood();
    st.foodHp = st.foodMana = 0;
    st.collectingFood = collectFood;
    }
  if(function!=0)
    owner.rules().invokeItem(this,function);
  owner.rules().onUseItem(*this,*item);
  int32_t collectedHp = 0, collectedMana = 0;
  if(itemUseFood) {
    itemUseFood->collectingFood = false;
    collectedHp = itemUseFood->foodHp;
    collectedMana = itemUseFood->foodMana;
    }
  if(use.food && !isDown() && (collectedHp!=0 || collectedMana!=0)) {
    auto& st = ensureItemUseFood();
    if(st.foodPool.remaining==0)
      st.foodPoolTick = owner.tickCount();
    Healing::add(st.foodPool,collectedHp,collectedMana);
    if(Bench::isActive()) {
      Bench::note(("food pool "+std::string(Bench::who(this))+": +"+std::to_string(collectedHp)+
                      " hp +"+std::to_string(collectedMana)+" mana over "+std::to_string(Healing::FoodDuration)+
                      " ms, pool "+std::to_string(st.foodPool.hp)+"/"+std::to_string(st.foodPool.mana)).c_str());
      }
    }
  if(Bench::isActive()) {
    const auto symbol = owner.rules().symbolName(use.item);
    Bench::note(("item use "+std::string(Bench::who(this))+": "+
                    (symbol.empty() ? name : std::string(symbol))+" effect at "+moment+", +"+
                    std::to_string(use.food ? collectedHp : attribute(ATR_HITPOINTS)-hp)+" hp +"+
                    std::to_string(use.food ? collectedMana : attribute(ATR_MANA)-mana)+" mana at "+
                    std::to_string(owner.tickCount()-use.started)+" ms").c_str());
    }
  delItem(use.item,1);
  if(itemUseFood && itemUseFood->itemUse.item==0 && itemUseFood->foodPool.remaining==0 && !itemUseFood->collectingFood)
    itemUseFood.reset();
  }

void Npc::interruptItemUse(std::string_view cause) {
  const bool inHand = isUsingItemInHand();
  const auto use = itemUseFood ? itemUseFood->itemUse : ItemUse{};
  if(use.item==0 && !inHand)
    return;
  if(use.item!=0 && Bench::isActive()) {
    const auto symbol = owner.rules().symbolName(use.item);
    Bench::note(("item use "+std::string(Bench::who(this))+": "+
                    (symbol.empty() ? std::to_string(use.item) : std::string(symbol))+
                    (inHand ? " cancelled by " : " interrupted by ")+
                    std::string(cause)+" at "+std::to_string(owner.tickCount()-use.started)+" ms, item kept").c_str());
    }
  if(itemUseFood) {
    itemUseFood->itemUse = {};
    if(itemUseFood->foodPool.remaining==0 && !itemUseFood->collectingFood)
      itemUseFood.reset();
    }
  if(hasItemUseAnimation()) {
    visual.pose().interruptItemUse();
    aniWaitTime = 0;
    }
  invent.setCurrentItem(0);
  invent.clearSlot(*this,"",false);
  }

void Npc::tickFoodPool() {
  if(!itemUseFood)
    return;
  auto& st = *itemUseFood;
  const auto now = owner.tickCount();
  const auto dt = now>=st.foodPoolTick ? now-st.foodPoolTick : 0;
  st.foodPoolTick = now;
  if(!Settings::physicsFlags().foodOverTime || isDown()) {
    Healing::clear(st.foodPool);
    if(st.itemUse.item==0 && !st.collectingFood)
      itemUseFood.reset();
    return;
    }
  const auto dose = Healing::advance(st.foodPool,dt,attribute(ATR_HITPOINTSMAX)-attribute(ATR_HITPOINTS),
                                                    attribute(ATR_MANAMAX)-attribute(ATR_MANA));
  changeAttribute(ATR_HITPOINTS,dose.hp,false);
  changeAttribute(ATR_MANA,dose.mana,false);
  if(itemUseFood && itemUseFood->itemUse.item==0 && itemUseFood->foodPool.remaining==0 && !itemUseFood->collectingFood)
    itemUseFood.reset();
  }

void Npc::setCurrentItem(size_t item) {
  invent.setCurrentItem(item);
  }

void Npc::unequipItem(size_t item) {
  invent.unequip(item,*this);
  }

void Npc::unequipItemByUid(modkit::ItemUid uid) {
  invent.unequipByUid(uid,*this);
  }
