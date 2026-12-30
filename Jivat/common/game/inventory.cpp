#include "inventory.h"
#include "resources.h"
#include <Tempest/Log>
#include <algorithm>
#include <array>
#include <limits>

#include "utils/hotpath.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/objects/interactive.h"
#include "world/world.h"
#include "game/gamerules.h"
#include "serialize.h"
#include "settings.h"
#include "game/gamehost.h"
#include "modkit/modhooks.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"

using namespace Tempest;

const Item& Inventory::Iterator::operator*() const {
  return *owner->items[at];
  }

const Item* Inventory::Iterator::operator ->() const {
  return owner->items[at].get();
  }

bool Inventory::Iterator::isEquipped() const {
  auto& cur = *owner->items[at];
  return subId==0 && cur.isEquipped();
  }

uint8_t Inventory::Iterator::slot() const {
  auto& cur = *owner->items[at];
  return subId==0 ? cur.slot() : Item::NSLOT;
  }

size_t Inventory::Iterator::count() const {
  auto& cur = *owner->items[at];
  if(!cur.isMulti()) {
    if(cur.isEquipped() && subId==0)
      return cur.equipCount();
    if(cur.isEquipped())
      return cur.count()-cur.equipCount();
    return cur.count();
    }
  return cur.count();
  }

Inventory::Iterator& Inventory::Iterator::operator++() {
  auto& it  = owner->items;
  auto& cur = *it[at];
  if(!cur.isMulti()) {
    if(cur.isEquipped() && cur.count()>1 && subId==0) {
      ++subId;
      return *this;
      }
    subId = 0;
    }
  at++;
  skipHidden();
  return *this;
  }

bool Inventory::Iterator::isValid() const {
  return at<owner->items.size();
  }

Inventory::Iterator::Iterator(Inventory::IteratorType t, const Inventory* owner)
  :type(t), owner(owner) {
  owner->sortItems();
  skipHidden();
  }

void Inventory::Iterator::skipHidden() {
  auto& it = owner->items;
  if(type==T_Trade) {
    while(at<it.size() && (it[at]->isEquipped() || it[at]->isGold()))
      ++at;
    }
  if(type==T_Ransack) {
    while(at<it.size() && it[at]->isEquipped()) {
      ++at;
      }
    }
  }


Inventory::Inventory() {
  }

Inventory::~Inventory() {
  }

Inventory& Inventory::operator=(Inventory&& other) noexcept {
  if(this == &other)
    return *this;
  items         = std::move(other.items);
  equipState    = std::move(other.equipState);
  changeVersion = other.changeVersion;
  sorted        = other.sorted;
  return *this;
  }

Inventory::EquipState& Inventory::ensureEquip() {
  if(equipState==nullptr)
    equipState = std::make_unique<EquipState>();
  return *equipState;
  }

Inventory::ExtraSlots& Inventory::ensureExtra() {
  auto& eq = ensureEquip();
  if(eq.extra==nullptr)
    eq.extra = std::make_unique<ExtraSlots>();
  return *eq.extra;
  }

bool Inventory::checkSlotConditions(Item* next, Npc& owner, bool force) {
  if(next==nullptr)
    return true;
  GameRules& vm = owner.world().rules();
  int32_t atr=0, nValue=0, plMag=0, itMag=0;
  if(!force && !next->checkCondUse(owner,atr,nValue)) {
    if(auto* host = owner.world().modHost(); host != nullptr && host->hasMods()) {
      modkit::RealWorldAdapter adapter(owner.world());
      modkit::ItemEquipHookInput in;
      in.actor = owner.entityId();
      in.itemId = adapter.canonicalItemIdOf(in.actor, next->uid());
      in.isPlayer = owner.isPlayer();
      in.failedAttribute = atr;
      in.requiredValue = nValue;
      // A handled rejection replaces the message, never the slot decision.
      if(host->dispatchItemEquip(adapter, in))
        return false;
      }
    vm.printCannotUseError(owner,atr,nValue);
    return false;
    }
  if(!force && !next->checkCondRune(owner,plMag,itMag)) {
    vm.printCannotCastError(owner,plMag,itMag);
    return false;
    }
  return true;
  }

bool Inventory::setEquipSlot(Item* EquipState::* member, Item* next, Npc& owner, bool force) {
  if(next==nullptr && equipState==nullptr)
    return false;
  if(!checkSlotConditions(next,owner,force))
    return false;
  auto& eq = ensureEquip();
  return setSlot(eq.*member,next,owner,force);
  }

bool Inventory::isEmpty() const {
  return items.empty() && (equipState==nullptr || equipState->active==nullptr);
  }

void Inventory::implLoad(Npc* owner, World& world, Serialize &s) {
  uint32_t sz=0;
  equipState.reset();
  items.clear();
  ++changeVersion;
  s.read(sz);
  items.reserve(std::min<size_t>(sz, 4096u));
  for(size_t i=0;i<sz;++i)
    items.emplace_back(std::make_unique<Item>(world,s,Item::T_Inventory));

  s.read(sz);
  if(sz>0) {
    auto& mdlSlots = ensureExtra().mdlSlots;
    mdlSlots.resize(sz);
    for(auto& i:mdlSlots) {
      s.read(i.slot);
      i.item = readPtr(s);
      }
    for(size_t i=0;i<mdlSlots.size();)
      if(mdlSlots[i].item==nullptr) {
        mdlSlots[i] = std::move(mdlSlots.back());
        mdlSlots.pop_back();
        } else {
        ++i;
        }
    }

  MdlSlot loadedAmmo, loadedState;
  s.read(loadedAmmo.slot);
  loadedAmmo.item = readPtr(s);
  s.read(loadedState.slot);
  loadedState.item = readPtr(s);
  if(!loadedAmmo.slot.empty() || loadedAmmo.item!=nullptr)
    ensureExtra().ammotSlot = std::move(loadedAmmo);
  if(!loadedState.slot.empty() || loadedState.item!=nullptr)
    ensureExtra().stateSlot = std::move(loadedState);

  Item* lArmor  = readPtr(s);
  Item* lBelt   = readPtr(s);
  Item* lAmulet = readPtr(s);
  Item* lRingL  = readPtr(s);
  Item* lRingR  = readPtr(s);
  Item* lMelee  = readPtr(s);
  Item* lRange  = readPtr(s);
  Item* lShield = readPtr(s);
  Item* lNumslot[8] = {};
  for(auto& i:lNumslot)
    i = readPtr(s);

  uint8_t id=255;
  s.read(id);
  int32_t lCurItem=0, lStateItem=0;
  s.read(lCurItem,lStateItem);

  bool hasNumslot = false;
  for(auto* i:lNumslot)
    if(i!=nullptr) {
      hasNumslot = true;
      break;
      }
  const bool activeInExtra = (3<=id && id<10);
  const bool needExtra = (equipState!=nullptr && equipState->extra!=nullptr) || hasNumslot || activeInExtra;
  const bool needEquip = needExtra ||
                         lArmor!=nullptr || lBelt!=nullptr || lAmulet!=nullptr ||
                         lRingL!=nullptr || lRingR!=nullptr || lMelee!=nullptr ||
                         lRange!=nullptr || lShield!=nullptr ||
                         id==1 || id==2 || lCurItem!=0 || lStateItem!=0;
  if(needEquip) {
    auto& eq = ensureEquip();
    eq.armor     = lArmor;
    eq.belt      = lBelt;
    eq.amulet    = lAmulet;
    eq.ringL     = lRingL;
    eq.ringR     = lRingR;
    eq.melee     = lMelee;
    eq.range     = lRange;
    eq.shield    = lShield;
    eq.curItem   = lCurItem;
    eq.stateItem = lStateItem;

    if(needExtra) {
      auto& ex = ensureExtra();
      for(size_t i=0;i<8;++i)
        ex.numslot[i] = lNumslot[i];
      }

    if(id==1)
      eq.active = &eq.melee;
    else if(id==2)
      eq.active = &eq.range;
    else if(3<=id && id<10)
      eq.active = &eq.extra->numslot[id-3];

    if(eq.extra!=nullptr) {
      const bool extraEmpty = eq.extra->mdlSlots.empty() &&
                              eq.extra->ammotSlot.slot.empty() && eq.extra->ammotSlot.item==nullptr &&
                              eq.extra->stateSlot.slot.empty() && eq.extra->stateSlot.item==nullptr &&
                              !hasNumslot && !activeInExtra;
      if(extraEmpty)
        eq.extra.reset();
      }

    const bool equipEmpty = eq.extra==nullptr &&
                            eq.armor==nullptr && eq.belt==nullptr && eq.amulet==nullptr &&
                            eq.ringL==nullptr && eq.ringR==nullptr && eq.melee==nullptr &&
                            eq.range==nullptr && eq.shield==nullptr &&
                            eq.active==nullptr && eq.curItem==0 && eq.stateItem==0;
    if(equipEmpty)
      equipState.reset();
    }

  if(owner!=nullptr)
    updateView(*owner);
  }

void Inventory::load(Serialize &s, Npc& owner) {
  implLoad(&owner,owner.world(),s);
  }

void Inventory::load(Serialize& s, Interactive&, World& w) {
  implLoad(nullptr,w,s);
  }

void Inventory::save(Serialize &fout) const {
  uint32_t sz=uint32_t(items.size());
  fout.write(sz);
  for(auto& i:items)
    i->save(fout);

  const auto* eq = equipState.get();
  const auto* ex = eq ? eq->extra.get() : nullptr;

  // Resolve all non-null slot pointers to their items[] indices in a single pass.
  // Layout: [0..7]=armor..shield, [8..15]=numslot[0..7], [16]=ammotSlot, [17]=stateSlot, [18..]=mdlSlots.
  constexpr size_t FixedSlots = 18;
  constexpr size_t StackSlots = 32;
  const size_t     mdlCount   = ex ? ex->mdlSlots.size() : 0u;
  const size_t     totalSlots = eq ? (ex ? (FixedSlots + mdlCount) : 8u) : 0u;

  std::array<const Item*, StackSlots> stackPtrs{};
  std::array<uint32_t,    StackSlots> stackIdxs{};
  std::array<uint32_t,    StackSlots> stackActive{};
  std::vector<const Item*>            heapPtrs;
  std::vector<uint32_t>               heapIdxs;
  std::vector<uint32_t>               heapActive;
  const Item** slotPtrs    = nullptr;
  uint32_t*    slotIdxs    = nullptr;
  uint32_t*    activeSlots = nullptr;

  if(eq != nullptr) {
    if(totalSlots <= StackSlots) {
      slotPtrs    = stackPtrs.data();
      slotIdxs    = stackIdxs.data();
      activeSlots = stackActive.data();
      } else {
      heapPtrs.assign(totalSlots, nullptr);
      heapIdxs.resize(totalSlots);
      heapActive.resize(totalSlots);
      slotPtrs    = heapPtrs.data();
      slotIdxs    = heapIdxs.data();
      activeSlots = heapActive.data();
      }
    std::fill_n(slotIdxs, totalSlots, uint32_t(-1));

    slotPtrs[0] = eq->armor;
    slotPtrs[1] = eq->belt;
    slotPtrs[2] = eq->amulet;
    slotPtrs[3] = eq->ringL;
    slotPtrs[4] = eq->ringR;
    slotPtrs[5] = eq->melee;
    slotPtrs[6] = eq->range;
    slotPtrs[7] = eq->shield;
    if(ex != nullptr) {
      for(size_t i = 0; i < 8; ++i)
        slotPtrs[8 + i] = ex->numslot[i];
      slotPtrs[16] = ex->ammotSlot.item;
      slotPtrs[17] = ex->stateSlot.item;
      for(size_t i = 0; i < mdlCount; ++i)
        slotPtrs[FixedSlots + i] = ex->mdlSlots[i].item;
      }

    size_t activeCount = 0;
    for(size_t s = 0; s < totalSlots; ++s) {
      if(slotPtrs[s] != nullptr)
        activeSlots[activeCount++] = uint32_t(s);
      }

    for(size_t i = 0; i < items.size() && activeCount > 0; ++i) {
      const Item* cur = items[i].get();
      for(size_t k = 0; k < activeCount; ) {
        const uint32_t s = activeSlots[k];
        if(slotPtrs[s] == cur) {
          slotIdxs[s]    = uint32_t(i);
          activeSlots[k] = activeSlots[--activeCount];
          } else {
          ++k;
          }
        }
      }
    }

  sz = ex ? uint32_t(mdlCount) : 0u;
  fout.write(sz);
  if(ex!=nullptr) {
    for(size_t i = 0; i < mdlCount; ++i)
      fout.write(ex->mdlSlots[i].slot, slotIdxs[FixedSlots + i]);
    fout.write(ex->ammotSlot.slot, slotIdxs[16]);
    fout.write(ex->stateSlot.slot, slotIdxs[17]);
    } else {
    fout.write(std::string_view{},uint32_t(-1));
    fout.write(std::string_view{},uint32_t(-1));
    }

  if(eq!=nullptr) {
    for(size_t i = 0; i < 8; ++i)
      fout.write(slotIdxs[i]);
    } else {
    for(int i=0;i<8;++i)
      fout.write(uint32_t(-1));
    }

  if(ex!=nullptr) {
    for(size_t i = 0; i < 8; ++i)
      fout.write(slotIdxs[8 + i]);
    } else {
    for(int i=0;i<8;++i)
      fout.write(uint32_t(-1));
    }

  uint8_t id=255;
  if(eq!=nullptr) {
    if(eq->active==&eq->melee)
      id=1;
    else if(eq->active==&eq->range)
      id=2;
    if(ex!=nullptr) {
      for(int i=0;i<8;++i)
        if(eq->active==&ex->numslot[i])
          id = uint8_t(3+i);
      }
    }
  fout.write(id);
  fout.write(eq ? eq->curItem : int32_t(0), eq ? eq->stateItem : int32_t(0));
  }

Inventory::Iterator Inventory::iterator(IteratorType t) const {
  return Iterator(t,this);
  }

int32_t Inventory::priceOf(size_t cls) const {
  for(auto& i:items)
    if(i->clsId()==cls)
      return i->cost();
  return 0;
  }

int32_t Inventory::buyPriceOf(size_t cls) const {
  for(auto& i:items)
    if(i->clsId()==cls)
      return i->buyCost();
  return 0;
  }

int32_t Inventory::sellPriceOf(size_t cls) const {
  for(auto& i:items)
    if(i->clsId()==cls)
      return i->sellCost();
  return 0;
  }

int32_t Inventory::priceOfUid(modkit::ItemUid uid) const {
  if(const auto* it = findByUid(uid))
    return it->cost();
  return 0;
  }

int32_t Inventory::buyPriceOfUid(modkit::ItemUid uid) const {
  if(const auto* it = findByUid(uid))
    return it->buyCost();
  return 0;
  }

int32_t Inventory::sellPriceOfUid(modkit::ItemUid uid) const {
  if(const auto* it = findByUid(uid))
    return it->sellCost();
  return 0;
  }

size_t Inventory::goldCount() const {
  size_t total = 0;
  for(auto& i:items)
    if(i->isGold())
      total += i->count();
  return total;
  }

size_t Inventory::itemCount(const size_t cls) const {
  size_t total = 0;
  for(auto& i:items)
    if(i->clsId()==cls)
      total += i->count();
  return total;
  }

size_t Inventory::countByUid(modkit::ItemUid uid) const {
  if(const auto* it = findByUid(uid))
    return it->count();
  return 0;
  }

Item* Inventory::findByUid(modkit::ItemUid uid) {
  if(!uid.valid())
    return nullptr;
  for(auto& i:items)
    if(i->uid()==uid)
      return i.get();
  return nullptr;
  }

const Item* Inventory::findByUid(modkit::ItemUid uid) const {
  if(!uid.valid())
    return nullptr;
  for(auto& i:items)
    if(i->uid()==uid)
      return i.get();
  return nullptr;
  }

Item* Inventory::findStackable(size_t cls, const modkit::ItemInstanceProps* props) {
  if(props!=nullptr && props->unique)
    return nullptr;
  for(auto& i:items) {
    if(i->clsId()==cls && modkit::ItemInstanceProps::canStack(i->props(),props))
      return i.get();
    }
  return nullptr;
  }

Item* Inventory::addItem(std::unique_ptr<Item> &&p) {
  if(p==nullptr)
    return nullptr;
  sorted=false;
  ++changeVersion;

  const auto cls = p->clsId();
  p->clearView();
  Item* it=findStackable(cls,p->props());
  if(it==nullptr) {
    items.emplace_back(std::move(p));
    return items.back().get();
    } else {
    it->setCount(it->count()+p->count());
    if(it->handle().owner!=p->handle().owner || it->handle().owner_guild!=p->handle().owner_guild) {
      auto& dst = it->mutableHandle();
      dst.owner       = p->handle().owner;
      dst.owner_guild = p->handle().owner_guild;
      }
    return it;
    }
  }

Item* Inventory::addItem(std::string_view name, size_t count, World &owner) {
  HotPath::Event event;
  auto&  vm = owner.rules();
  size_t id = vm.findSymbolIndex(name);
  if(id!=size_t(-1))
    return addItem(id,count,owner);
  return nullptr;
  }

Item* Inventory::addItem(size_t itemSymbol, size_t count, World &owner) {
  HotPath::Event event;
  if(count<=0)
    return nullptr;

  const modkit::ItemArchetype* arch = nullptr;
  if(itemSymbol <= std::numeric_limits<uint32_t>::max()) {
    const uint32_t rtId = uint32_t(itemSymbol);
    const auto& registry = owner.contentRegistry();
    arch = registry.findItemByRuntimeId(rtId);
    if(arch != nullptr) {
      if(arch->disabled)
        return nullptr;
      } else if(registry.hasRemovedItems() || registry.hasDisabledItems()) {
      if(registry.isItemDisabled(owner.rules().symbolName(itemSymbol)))
        return nullptr;
      }
    }

  sorted=false;
  ++changeVersion;

  const bool stackable = (arch==nullptr) ? true : arch->stackable;
  const modkit::ItemInstanceProps* defProps =
      (arch!=nullptr && arch->defaultProps.has_value() && !arch->defaultProps->empty())
          ? &(*arch->defaultProps)
          : nullptr;

  if(stackable) {
    if(Item* it=findStackable(itemSymbol,defProps)) {
      it->setCount(it->count()+count);
      return it;
      }
    }

  try {
    if(!stackable && count>1) {
      const size_t needed = items.size() + std::min<size_t>(count, 4096u);
      if(needed > items.capacity()) {
        const size_t doubled = (items.capacity() <= std::numeric_limits<size_t>::max() / 2u)
                                   ? (items.capacity() * 2u)
                                   : needed;
        items.reserve(std::max(needed, doubled));
        }
      Item* last = nullptr;
      for(size_t n=0; n<count; ++n) {
        std::unique_ptr<Item> ptr{new Item(owner,itemSymbol,Item::T_Inventory)};
        ptr->setCount(1);
        if(defProps!=nullptr)
          ptr->setProps(*defProps);
        ptr->mutableProps().unique = true;
        items.emplace_back(std::move(ptr));
        last = items.back().get();
        }
      return last;
      }
    std::unique_ptr<Item> ptr{new Item(owner,itemSymbol,Item::T_Inventory)};
    ptr->setCount(count);
    if(defProps!=nullptr)
      ptr->setProps(*defProps);
    if(!stackable)
      ptr->mutableProps().unique = true;
    items.emplace_back(std::move(ptr));
    return items.back().get();
    }
  catch(const std::runtime_error&) {
    Log::e("[invalid call in VM, while initializing item: ",itemSymbol,"]");
    return nullptr;
    }
  }

bool Inventory::isInEquipSlot(const Item* it) const noexcept {
  if(equipState == nullptr || it == nullptr)
    return false;
  const auto& eq = *equipState;
  if(eq.armor == it || eq.belt == it || eq.amulet == it || eq.ringL == it ||
     eq.ringR == it || eq.melee == it || eq.range == it || eq.shield == it)
    return true;
  if(eq.extra != nullptr) {
    for(const auto* slotIt : eq.extra->numslot)
      if(slotIt == it)
        return true;
    }
  return false;
  }

void Inventory::compactNullItems() noexcept {
  size_t write = 0;
  for(size_t read = 0; read < items.size(); ++read) {
    if(items[read] != nullptr) {
      if(write != read)
        items[write] = std::move(items[read]);
      ++write;
      }
    }
  items.resize(write);
  }

void Inventory::delItem(size_t itemSymbol, size_t count, Npc& owner) {
  size_t remaining = count;
  bool   hasNulls  = false;
  struct NullCompactor final {
    Inventory& inv;
    bool&      active;
    ~NullCompactor() noexcept {
      if(active)
        inv.compactNullItems();
      }
    } compactor{*this, hasNulls};

  size_t i = 0;
  while(remaining > 0 && i < items.size()) {
    Item* it = items[i].get();
    if(it == nullptr || it->clsId() != itemSymbol) {
      ++i;
      continue;
      }
    const size_t take = std::min(remaining, it->count());
    if(it->count() > take) {
      ++changeVersion;
      it->setCount(it->count() - take);
      remaining -= take;
      break;
      }
    if(it->isEquipped() || isInEquipSlot(it)) {
      if(hasNulls) {
        compactNullItems();
        hasNulls = false;
        }
      delItem(it, take, owner);
      remaining -= take;
      i = 0;
      continue;
      }
    ++changeVersion;
    it->setCount(0);
    if(equipState != nullptr && equipState->extra != nullptr) {
      auto& mdlSlots = equipState->extra->mdlSlots;
      for(size_t s = 0; s < mdlSlots.size();) {
        if(mdlSlots[s].item == it) {
          mdlSlots[s] = std::move(mdlSlots.back());
          mdlSlots.pop_back();
          } else {
          ++s;
          }
        }
      }
    sorted = false;
    items[i].reset();
    hasNulls = true;
    remaining -= take;
    ++i;
    }
  }

void Inventory::delItemByUid(modkit::ItemUid uid, size_t count, Npc& owner) {
  if(count==0)
    return;
  delItem(findByUid(uid),count,owner);
  }

void Inventory::delItem(Item *it, size_t count, Npc& owner) {
  if(it==nullptr)
    return;
  ++changeVersion;

  if(it->count()>count)
    it->setCount(it->count()-count); else
    it->setCount(0);

  if(it->count()>0)
    return;

  // unequip, if have to
  unequip(it,owner);

  // clear slots
  if(equipState!=nullptr && equipState->extra!=nullptr) {
    auto& mdlSlots = equipState->extra->mdlSlots;
    for(size_t i=0;i<mdlSlots.size();)
      if(mdlSlots[i].item==it) {
        mdlSlots[i] = std::move(mdlSlots.back());
        mdlSlots.pop_back();
        } else {
        ++i;
        }
    }
  sorted=false;

  for(size_t i=0;i<items.size();++i)
    if(items[i].get()==it){
      items.erase(items.begin()+int(i));
      break;
      }
  }

size_t Inventory::transfer(Inventory &to, Inventory &from, Npc* fromNpc, size_t itemSymbol, size_t count, World &wrld) {
  size_t remaining = count;
  if(&to == &from) {
    for(size_t i=0; i<from.items.size() && remaining>0; ) {
      auto& it = *from.items[i];
      if(it.clsId()!=itemSymbol) {
        ++i;
        continue;
        }

      from.sorted = false;
      to.sorted   = false;
      ++from.changeVersion;
      ++to.changeVersion;

      const size_t take = std::min(remaining,it.count());
      if(it.count()==take) {
        if(it.isEquipped()) {
          if(fromNpc==nullptr){
            Log::e("Inventory: invalid transfer call");
            return count - remaining; // error
            }
          Item* equippedPtr = &it;
          from.unequip(equippedPtr,*fromNpc);
          const uint32_t curIdx = from.indexOf(equippedPtr);
          if(curIdx==uint32_t(-1)) {
            i = 0;
            continue;
            }
          i = curIdx;
          }
        // Erase before addItem so self-transfer never leaves a nullptr hole in items during findStackable.
        auto moved = std::move(from.items[i]);
        from.items.erase(from.items.begin() + std::ptrdiff_t(i));
        to.addItem(std::move(moved));
        } else {
        auto cloned = it.cloneProps();
        it.setCount(it.count()-take);
        auto split = std::make_unique<Item>(wrld,itemSymbol,Item::T_Inventory);
        split->setCount(take);
        if(cloned)
          split->setProps(std::move(*cloned));
        to.addItem(std::move(split));
        ++i;
        }
      remaining -= take;
      }
    return count - remaining;
    }

  bool hasNulls = false;
  struct NullCompactor final {
    Inventory& inv;
    bool&      active;
    ~NullCompactor() noexcept {
      if(active)
        inv.compactNullItems();
      }
    } compactor{from, hasNulls};

  size_t i = 0;
  while(i < from.items.size() && remaining > 0) {
    Item* it = from.items[i].get();
    if(it == nullptr || it->clsId() != itemSymbol) {
      ++i;
      continue;
      }

    from.sorted = false;
    to.sorted   = false;
    ++from.changeVersion;
    ++to.changeVersion;

    const size_t take = std::min(remaining, it->count());
    if(it->count() == take) {
      if(it->isEquipped()) {
        if(fromNpc == nullptr) {
          Log::e("Inventory: invalid transfer call");
          return count - remaining; // error
          }
        if(hasNulls) {
          from.compactNullItems();
          hasNulls = false;
          }
        from.unequip(it, *fromNpc);
        const uint32_t curIdx = from.indexOf(it);
        if(curIdx != uint32_t(-1)) {
          to.addItem(std::move(from.items[curIdx]));
          from.items.erase(from.items.begin() + std::ptrdiff_t(curIdx));
          i = curIdx;
          } else {
          i = 0;
          continue;
          }
        } else {
        // Set hasNulls before to.addItem so even an exception on the first move compacts from.items.
        auto moved = std::move(from.items[i]);
        hasNulls = true;
        to.addItem(std::move(moved));
        ++i;
        }
      } else {
      // Compact before Item construction so createItem() scripts never observe null holes in from.items.
      if(hasNulls) {
        from.compactNullItems();
        hasNulls = false;
        }
      auto cloned = it->cloneProps();
      it->setCount(it->count() - take);
      auto split = std::make_unique<Item>(wrld, itemSymbol, Item::T_Inventory);
      split->setCount(take);
      if(cloned)
        split->setProps(std::move(*cloned));
      to.addItem(std::move(split));
      remaining -= take;
      break;
      }
    remaining -= take;
    }
  return count - remaining;
  }

size_t Inventory::transferByUid(Inventory& to, Inventory& from, Npc* fromNpc,
                                modkit::ItemUid uid, size_t count, World& wrld) {
  if(!uid.valid() || count==0)
    return 0;
  for(size_t i=0; i<from.items.size(); ++i) {
    auto& it = *from.items[i];
    if(it.uid()!=uid)
      continue;

    from.sorted = false;
    to.sorted   = false;
    ++from.changeVersion;
    ++to.changeVersion;

    const size_t moved = std::min(count,it.count());
    if(moved==0)
      return 0;

    if(it.count()==moved) {
      if(it.isEquipped()) {
        if(fromNpc==nullptr) {
          Log::e("Inventory: invalid transfer call");
          return 0;
          }
        from.unequip(&it,*fromNpc);
        }
      to.addItem(std::move(from.items[i]));
      from.items.erase(from.items.begin()+int(i));
      } else {
      it.setCount(it.count()-moved);
      auto split = std::make_unique<Item>(wrld,it.clsId(),Item::T_Inventory);
      split->setCount(moved);
      if(auto cloned = it.cloneProps())
        split->setProps(std::move(*cloned));
      to.addItem(std::move(split));
      }
    return moved;
    }
  return 0;
  }

Item *Inventory::getItem(size_t instance) {
  return findByClass(instance);
  }

bool Inventory::unequip(size_t cls, Npc &owner) {
  Item* it=findByClass(cls);
  if(it==nullptr || !it->isEquipped())
    return false;
  unequip(it,owner);
  return true;
  }

bool Inventory::unequipByUid(modkit::ItemUid uid, Npc& owner) {
  Item* it=findByUid(uid);
  if(it==nullptr || !it->isEquipped())
    return false;
  unequip(it,owner);
  return true;
  }

void Inventory::unequip(Item *it, Npc &owner) {
  if(it==nullptr)
    return;
  if(equipState!=nullptr) {
    auto& eq = *equipState;
    if(eq.armor==it) {
      setSlot(eq.armor,nullptr,owner,false);
      return;
      }
    if(eq.belt==it) {
      setSlot(eq.belt,nullptr,owner,false);
      return;
      }
    if(eq.amulet==it) {
      setSlot(eq.amulet,nullptr,owner,false);
      return;
      }
    if(eq.ringL==it) {
      setSlot(eq.ringL,nullptr,owner,false);
      return;
      }
    if(eq.ringR==it) {
      setSlot(eq.ringR,nullptr,owner,false);
      return;
      }
    if(eq.melee==it) {
      setSlot(eq.melee,nullptr,owner,false);
      return;
      }
    if(eq.range==it) {
      setSlot(eq.range,nullptr,owner,false);
      return;
      }
    if(eq.shield==it) {
      setSlot(eq.shield,nullptr,owner,false);
      return;
      }

    if(eq.extra!=nullptr) {
      for(auto& i:eq.extra->numslot)
        if(i==it)
          setSlot(i,nullptr,owner,false);
      }
    }
  if(it->isEquipped()) {
    // error
    Log::e("[",owner.displayName().data(),"] inconsistent inventory state");
    setSlot(it,nullptr,owner,false);
    }
  }

bool Inventory::setSlot(Item *&slot, Item* next, Npc& owner, bool force) {
  if(!checkSlotConditions(next,owner,force))
    return false;

  GameRules& vm = owner.world().rules();

  if(slot!=nullptr) {
    Item* prev     = slot;
    auto& itData   = prev->handle();
    auto  mainFlag = ItmFlags(itData.main_flag);
    auto  flag     = ItmFlags(itData.flags);

    applyArmor(*prev,owner,-1);
    if(prev->isEquipped())
      prev->setAsEquipped(false);
    if(equipState!=nullptr && &slot==equipState->active)
      applyWeaponStats(owner,*prev,-1);
    slot=nullptr;

    if(flag & ITM_SHIELD){
      owner.setShield(ItemView());
      }
    else if(mainFlag & ITM_CAT_ARMOR){
      owner.updateArmor();
      }
    else if(mainFlag & ITM_CAT_NF){
      owner.setSword(ItemView());
      }
    else if(mainFlag & ITM_CAT_FF){
      owner.setRangedWeapon(ItemView());
      }
    vm.invokeItem(&owner,uint32_t(itData.on_unequip));
    vm.onEquipItem(owner,*prev,false);
    }

  if(next==nullptr)
    return false;

  auto& itData = next->handle();
  slot=next;
  slot->setAsEquipped(true);
  slot->setSlot(slotId(slot));
  applyArmor(*slot,owner,1);

  updateArmorView (owner);
  updateSwordView (owner);
  updateBowView   (owner);
  updateShieldView(owner);
  if(equipState!=nullptr && &slot==equipState->active) {
    updateRuneView  (owner);
    applyWeaponStats(owner,*slot,1);
    }
  vm.invokeItem(&owner,uint32_t(itData.on_equip));
  vm.onEquipItem(owner,*slot,true);
  return true;
  }

void Inventory::updateView(Npc& owner) {
  const auto* residency=owner.world().chunkResidency();
  const auto texturePosition=owner.position();
  Resources::TextureLoadScope textureLoadScope(!owner.isPlayer() && residency &&
      residency->textureDistance(ChunkId::fromPosition(texturePosition.x,texturePosition.z))>2);
  auto& world = owner.world();

  updateArmorView (owner);
  updateSwordView (owner);
  updateBowView   (owner);
  updateShieldView(owner);
  updateRuneView  (owner);

  if(equipState!=nullptr && equipState->extra!=nullptr) {
    auto& ex = *equipState->extra;
    for(auto& i:ex.mdlSlots) {
      auto  vbody  = ItemView(world,i.item->handle());
      owner.setSlotItem(std::move(vbody),i.slot);
      }
    if(ex.ammotSlot.item!=nullptr) {
      auto  vbody  = ItemView(world,ex.ammotSlot.item->handle());
      owner.setAmmoItem(std::move(vbody),ex.ammotSlot.slot);
      }
    if(ex.stateSlot.item!=nullptr) {
      auto  vitm   = ItemView(world,ex.stateSlot.item->handle());
      owner.setStateItem(std::move(vitm),ex.stateSlot.slot);
      }
    }
  owner.updateQuiver();
  }

void Inventory::updateArmorView(Npc& owner) {
  if(equipState==nullptr || equipState->armor==nullptr)
    return;

  auto& itData = equipState->armor->handle();
  auto  flag   = ItmFlags(itData.main_flag);
  if(flag & ITM_CAT_ARMOR)
    owner.updateArmor();
  }

void Inventory::updateSwordView(Npc &owner) {
  const auto* residency=owner.world().chunkResidency();
  const auto texturePosition=owner.position();
  Resources::TextureLoadScope textureLoadScope(!owner.isPlayer() && residency &&
      residency->textureDistance(ChunkId::fromPosition(texturePosition.x,texturePosition.z))>2);
  if(equipState==nullptr || equipState->melee==nullptr) {
    owner.setSword(ItemView());
    return;
    }

  auto  vbody  = ItemView(owner.world(),equipState->melee->handle());
  owner.setSword(std::move(vbody));
  }

void Inventory::updateBowView(Npc &owner) {
  const auto* residency=owner.world().chunkResidency();
  const auto texturePosition=owner.position();
  Resources::TextureLoadScope textureLoadScope(!owner.isPlayer() && residency &&
      residency->textureDistance(ChunkId::fromPosition(texturePosition.x,texturePosition.z))>2);
  if(equipState==nullptr || equipState->range==nullptr) {
    owner.setRangedWeapon(ItemView());
    return;
    }

  auto flag = equipState->range->mainFlag();
  if(flag & ITM_CAT_FF){
    auto  vbody  = ItemView(owner.world(),equipState->range->handle());
    owner.setRangedWeapon(std::move(vbody));
    }
  }

void Inventory::updateShieldView(Npc& owner) {
  const auto* residency=owner.world().chunkResidency();
  const auto texturePosition=owner.position();
  Resources::TextureLoadScope textureLoadScope(!owner.isPlayer() && residency &&
      residency->textureDistance(ChunkId::fromPosition(texturePosition.x,texturePosition.z))>2);
  if(equipState==nullptr || equipState->shield==nullptr) {
    owner.setShield(ItemView());
    return;
    }

  auto flag = ItmFlags(equipState->shield->itemFlag());
  if(flag & ITM_SHIELD){
    auto  vbody  = ItemView(owner.world(),equipState->shield->handle());
    owner.setShield(std::move(vbody));
    }
  }

void Inventory::updateRuneView(Npc &owner) {
  if(equipState==nullptr || equipState->active==nullptr || *equipState->active==nullptr)
    return;

  auto* sp = *equipState->active;
  if(!sp->isSpellOrRune())
    return;

  const VisualFx* vfx = owner.world().rules().spellVfx(sp->spellId());
  if(vfx != nullptr)
    owner.setMagicWeapon(Effect(*vfx,owner.world(),owner,SpellFxKey::Init));
  else
    owner.setMagicWeapon(Effect());
  }

void Inventory::equipBestMeleeWeapon(Npc &owner) {
  auto a = bestMeleeWeapon(owner);
  if(a!=nullptr)
    setEquipSlot(&EquipState::melee,a,owner,false);
  }

void Inventory::equipBestRangedWeapon(Npc &owner) {
  auto a = bestRangedWeapon(owner);
  if(a!=nullptr)
    setEquipSlot(&EquipState::range,a,owner,false);
  }

void Inventory::unequipWeapons(GameRules &, Npc &owner) {
  if(equipState==nullptr)
    return;
  setSlot(equipState->melee, nullptr,owner,false);
  setSlot(equipState->range, nullptr,owner,false);
  setSlot(equipState->shield,nullptr,owner,false);
  }

void Inventory::unequipArmor(GameRules &, Npc &owner) {
  if(equipState==nullptr)
    return;
  setSlot(equipState->armor,nullptr,owner,false);
  }

void Inventory::clear(GameRules&, Npc&, bool includeMissionItm) {
  size_t write = 0;
  for(size_t read = 0; read < items.size(); ++read) {
    auto& i = items[read];
    if(i->isEquipped() || (i->isMission() && !includeMissionItm)) {
      if(write != read)
        items[write] = std::move(i);
      ++write;
      }
    }
  items.resize(write); // Gothic don't clear items, which are in use
  ++changeVersion;
  }

void Inventory::clear(GameRules&, Interactive&, bool includeMissionItm) {
  size_t write = 0;
  for(size_t read = 0; read < items.size(); ++read) {
    auto& i = items[read];
    if(i->isMission() && !includeMissionItm) {
      if(write != read)
        items[write] = std::move(i);
      ++write;
      }
    }
  items.resize(write); // Gothic don't clear items, which are in use
  ++changeVersion;
  }

bool Inventory::hasSpell(int32_t splId) const {
  for(auto& i:items)
    if(i->spellId()==splId)
      return true;
  return false;
  }

bool Inventory::hasMissionItems() const {
  for(auto& i:items)
    if(i->isMission())
      return true;
  return false;
  }

const Item *Inventory::activeWeapon() const {
  if(equipState!=nullptr && equipState->active!=nullptr)
    return *equipState->active;
  return nullptr;
  }

bool Inventory::hasRangedWeaponWithAmmo() const {
  if(items.empty())
    return false;
  constexpr size_t StackCap = 8;
  std::array<uint32_t, StackCap> stackWanted{};
  size_t                         stackCount = 0;
  std::vector<uint32_t>          heapWanted;

  for(const auto& i : items) {
    const uint32_t cls = uint32_t(i->handle().munition);
    if(cls == 0)
      continue;
    if(heapWanted.empty()) {
      bool dup = false;
      for(size_t k = 0; k < stackCount; ++k) {
        if(stackWanted[k] == cls) {
          dup = true;
          break;
          }
        }
      if(dup)
        continue;
      if(stackCount < StackCap) {
        stackWanted[stackCount++] = cls;
        } else {
        heapWanted.reserve(StackCap * 2u);
        heapWanted.insert(heapWanted.end(), stackWanted.begin(), stackWanted.end());
        heapWanted.push_back(cls);
        }
      } else {
      heapWanted.push_back(cls);
      }
    }

  if(stackCount == 0 && heapWanted.empty())
    return false;

  if(heapWanted.empty()) {
    for(const auto& it : items) {
      const size_t cls = it->clsId();
      for(size_t k = 0; k < stackCount; ++k) {
        if(cls == size_t(stackWanted[k]))
          return true;
        }
      }
    return false;
    }

  std::sort(heapWanted.begin(), heapWanted.end());
  heapWanted.erase(std::unique(heapWanted.begin(), heapWanted.end()), heapWanted.end());
  for(const auto& it : items) {
    const size_t cls = it->clsId();
    if(cls <= std::numeric_limits<uint32_t>::max() &&
       std::binary_search(heapWanted.begin(), heapWanted.end(), uint32_t(cls)))
      return true;
    }
  return false;
  }

Item *Inventory::activeWeapon() {
  if(equipState!=nullptr && equipState->active!=nullptr)
    return *equipState->active;
  return nullptr;
  }

void Inventory::switchActiveWeaponFist() {
  auto& eq = ensureEquip();
  if(eq.active==&eq.melee)
    eq.active=nullptr; else
    eq.active=&eq.melee;
  }

void Inventory::switchActiveWeapon(Npc& owner, uint8_t slot) {
  if(equipState==nullptr)
    return;
  auto& eq = *equipState;
  if(eq.active!=nullptr && *eq.active!=nullptr)
    applyWeaponStats(owner,**eq.active,-1);
  eq.active=nullptr;

  if(slot==Item::NSLOT)
    return;

  Item** next=nullptr;
  if(slot==1)
    next=&eq.melee;
  if(slot==2)
    next=&eq.range;
  if(3<=slot && slot<=10 && eq.extra!=nullptr)
    next=&eq.extra->numslot[slot-3];
  if(next==eq.active)
    return;
  if(next!=nullptr && *next!=nullptr)
    eq.active=next;

  if(eq.active!=nullptr && *eq.active!=nullptr)
    applyWeaponStats(owner,**eq.active,1);
  }

void Inventory::switchActiveSpell(int32_t spell, Npc& owner) {
  if(equipState!=nullptr && equipState->extra!=nullptr) {
    auto& numslot = equipState->extra->numslot;
    for(uint8_t i=0;i<8;++i) {
      auto s = numslot[i];
      if(s!=nullptr && s->isSpellOrRune() && s->spellId()==spell){
        switchActiveWeapon(owner,uint8_t(i+3));
        updateRuneView(owner);
        return;
        }
      }
    }

  for(auto& i:items)
    if(i->spellId()==spell){
      auto& ex = ensureExtra();
      setSlot(ex.numslot[0],i.get(),owner,true);
      switchActiveWeapon(owner,3);
      updateRuneView(owner);
      return;
      }
  }

uint8_t Inventory::currentSpellSlot() const {
  if(equipState==nullptr || equipState->extra==nullptr || equipState->active==nullptr)
    return Item::NSLOT;
  for(uint8_t i=0;i<8;++i){
    if(equipState->active==&equipState->extra->numslot[i])
      return uint8_t(i+3);
    }
  return Item::NSLOT;
  }

bool Inventory::hasStateItem() const {
  return equipState!=nullptr && (equipState->stateItem!=0 || (equipState->extra!=nullptr && equipState->extra->stateSlot.item!=nullptr));
  }

void Inventory::putCurrentToSlot(Npc& owner, std::string_view slot) {
  if(equipState==nullptr)
    return;
  if(equipState->curItem>0) {
    putToSlot(owner,size_t(equipState->curItem),slot);
    equipState->curItem = 0;
    return;
    }
  if(equipState->stateItem>0)
    implPutState(owner,size_t(equipState->stateItem),slot);
  }

void Inventory::putToSlot(Npc& owner, size_t cls, std::string_view slot) {
  const auto* residency=owner.world().chunkResidency();
  const auto texturePosition=owner.position();
  Resources::TextureLoadScope textureLoadScope(!owner.isPlayer() && residency &&
      residency->textureDistance(ChunkId::fromPosition(texturePosition.x,texturePosition.z))>2);
  clearSlot(owner,slot,false);

  Item* it=findByClass(cls);
  if(it==nullptr)
    it = addItem(cls,1,owner.world());
  if(it==nullptr)
    return;

  auto& mdlSlots = ensureExtra().mdlSlots;
  for(auto& i:mdlSlots)
    if(i.slot==slot) {
      i.item = it;

      auto  vitm   = ItemView(owner.world(),it->handle());
      owner.setSlotItem(std::move(vitm),slot);
      return;
      }
  mdlSlots.emplace_back();
  MdlSlot& sl = mdlSlots.back();
  sl.slot = slot;
  sl.item = it;
  auto  vitm   = ItemView(owner.world(),it->handle());
  owner.setSlotItem(std::move(vitm),slot);
  }

bool Inventory::clearSlot(Npc& owner, std::string_view slot, bool remove) {
  uint32_t count = 0;
  const bool all = slot.empty();
  if(equipState==nullptr || equipState->extra==nullptr) {
    if(all)
      implPutState(owner,0,"");
    return false;
    }
  auto& ex = *equipState->extra;
  for(size_t i=0;i<ex.mdlSlots.size();)
    if(all || ex.mdlSlots[i].slot==slot) {
      owner.clearSlotItem(slot);
      auto last = ex.mdlSlots[i].item;
      if(i+1!=ex.mdlSlots.size())
        ex.mdlSlots[i] = std::move(ex.mdlSlots.back());
      ex.mdlSlots.pop_back();
      if(remove)
        delItem(last,1,owner);
      ++count;
      } else {
      ++i;
      }
  if(all || ex.stateSlot.slot==slot) {
    if(ex.stateSlot.item!=nullptr)
      ++count;
    implPutState(owner,0,ex.stateSlot.slot);
    }
  return count>0;
  }

void Inventory::putAmmunition(Npc& owner, size_t cls, std::string_view slot) {
  const auto* residency=owner.world().chunkResidency();
  const auto texturePosition=owner.position();
  Resources::TextureLoadScope textureLoadScope(!owner.isPlayer() && residency &&
      residency->textureDistance(ChunkId::fromPosition(texturePosition.x,texturePosition.z))>2);
  Item* it = (cls==0 ? nullptr : findByClass(cls));
  if(it==nullptr) {
    if(equipState!=nullptr && equipState->extra!=nullptr) {
      equipState->extra->ammotSlot.slot.clear();
      equipState->extra->ammotSlot.item = nullptr;
      }
    owner.setAmmoItem(ItemView(),"");
    return;
    }

  auto& ammotSlot = ensureExtra().ammotSlot;
  ammotSlot.slot = slot;
  ammotSlot.item = it;
  auto& itData = it->handle();
  auto  vitm   = ItemView(owner.world(),itData);
  owner.setAmmoItem(std::move(vitm),slot);
  }

void Inventory::implPutState(Npc& owner, size_t cls, std::string_view slot) {
  const auto* residency=owner.world().chunkResidency();
  const auto texturePosition=owner.position();
  Resources::TextureLoadScope textureLoadScope(!owner.isPlayer() && residency &&
      residency->textureDistance(ChunkId::fromPosition(texturePosition.x,texturePosition.z))>2);
  Item* it = (cls==0 ? nullptr : findByClass(cls));
  if(it==nullptr) {
    if(equipState!=nullptr && equipState->extra!=nullptr) {
      equipState->extra->stateSlot.slot.clear();
      equipState->extra->stateSlot.item = nullptr;
      }
    owner.setStateItem(ItemView(),"");
    return;
    }

  auto& stateSlot = ensureExtra().stateSlot;
  stateSlot.slot = slot;
  stateSlot.item = it;
  auto  vitm   = ItemView(owner.world(),it->handle());
  owner.setStateItem(std::move(vitm),slot);
  }

bool Inventory::putState(Npc& owner, size_t cls, int state) {
  Item* it = (cls==0 ? nullptr : findByClass(cls));
  if(it==nullptr) {
    setStateItem(0);
    return owner.stopItemStateAnim();
    }

  if(!owner.setAnimItem(it->handle().scheme_name,state))
    return false;

  setCurrentItem(0);
  setStateItem(cls);
  return true;
  }

void Inventory::moveItem(Npc& owner, Inventory& invNpc, Interactive& mobsi) {
  const auto& ownerInv = owner.inventory();
  if(ownerInv.equipState==nullptr || ownerInv.equipState->extra==nullptr || ownerInv.equipState->extra->mdlSlots.empty())
    return;
  if(invNpc.equipState==nullptr || invNpc.equipState->extra==nullptr || invNpc.equipState->extra->mdlSlots.empty())
    return;

  // DEF_PLACE_ITEM has no slot parameter, so assume ZS_SLOT, based on testing
  std::string_view zsSlot = "ZS_SLOT";

  auto& world    = owner.world();
  auto& npcSlots = invNpc.equipState->extra->mdlSlots;
  auto& slot     = npcSlots.back();

  auto  vbody  = ItemView(world,slot.item->handle());
  mobsi.setSlotItem(std::move(vbody), zsSlot);

  auto& mobsiSlots = mobsi.inventory().ensureExtra().mdlSlots;
  mobsiSlots.resize(1);
  MdlSlot& sl = mobsiSlots.back();
  sl.slot = zsSlot;
  sl.item = slot.item;

  auto itm = slot.item;
  owner.clearSlotItem(slot.slot);
  npcSlots.pop_back();
  invNpc.delItem(itm,1,owner);
  }

void Inventory::setCurrentItem(size_t cls) {
  if(cls==0 && equipState==nullptr)
    return;
  ensureEquip().curItem = int32_t(cls);
  }

void Inventory::setStateItem(size_t cls) {
  if(cls==0 && equipState==nullptr)
    return;
  ensureEquip().stateItem = int32_t(cls);
  }

bool Inventory::equipNumSlot(Item *next, uint8_t slotHint, Npc &owner, bool force) {
  if(slotHint!=Item::NSLOT && (slotHint<3 || slotHint>10))
    return false;
  if(!checkSlotConditions(next,owner,force))
    return false;
  if(next==nullptr && (equipState==nullptr || equipState->extra==nullptr))
    return false;

  auto& ex = ensureExtra();
  if(slotHint!=Item::NSLOT) {
    return setSlot(ex.numslot[slotHint-3],next,owner,force);
    }

  for(auto& i:ex.numslot) {
    if(i==nullptr) {
      setSlot(i,next,owner,force);
      return true;
      }
    }
  return false;
  }

void Inventory::applyArmor(Item &it, Npc &owner, int32_t sgn) {
  for(size_t i=0;i<PROT_MAX;++i){
    auto v = owner.protection(Protection(i));
    owner.changeProtection(Protection(i),v+it.handle().protection[i]*sgn);
    }
  }

bool Inventory::use(size_t cls, Npc &owner, uint8_t slotHint, bool force) {
  return useItem(findByClass(cls),owner,slotHint,force);
  }

bool Inventory::useByUid(modkit::ItemUid uid, Npc& owner, uint8_t slotHint, bool force) {
  return useItem(findByUid(uid),owner,slotHint,force);
  }

bool Inventory::useItem(Item* it, Npc& owner, uint8_t slotHint, bool force) {
  if(it==nullptr)
    return false;

  if(!force) {
    if(auto* mh = owner.world().modHost(); mh!=nullptr && mh->hasMods()) {
      const auto uid = it->uid();
      modkit::RealWorldAdapter adapter(owner.world());
      adapter.setDocumentHandler([&owner](const modkit::DocumentOpenSpec& spec) {
        return owner.world().rules().openModDocument(owner, spec);
        });
      if(mh->dispatchItemUse(adapter, owner.entityId(), uid))
        return true;
      it = findByUid(uid);
      if(it==nullptr)
        return true;
      }
    }

  auto& itData   = it->handle();
  auto  mainflag = ItmFlags(itData.main_flag);
  auto  flag     = ItmFlags(itData.flags);

  if(flag & ITM_SHIELD)
    return setEquipSlot(&EquipState::shield,it,owner,force);

  if(mainflag & ITM_CAT_NF)
    return setEquipSlot(&EquipState::melee,it,owner,force);

  if(mainflag & ITM_CAT_FF)
    return setEquipSlot(&EquipState::range,it,owner,force);

  if(mainflag & ITM_CAT_RUNE) {
    if(it->isEquipped() && slotHint==it->slot())
      return false;
    if(it->isEquipped())
      unequip(it,owner);
    return equipNumSlot(it,slotHint,owner,force);
    }

  if(mainflag & ITM_CAT_ARMOR)
    return setEquipSlot(&EquipState::armor,it,owner,force);

  if(flag & ITM_BELT)
    return setEquipSlot(&EquipState::belt,it,owner,force);

  if(flag & ITM_AMULET)
    return setEquipSlot(&EquipState::amulet,it,owner,force);

  if(flag & ITM_RING) {
    if(equipState==nullptr || equipState->ringL==nullptr)
      return setEquipSlot(&EquipState::ringL,it,owner,force);
    if(equipState->ringR==nullptr)
      return setEquipSlot(&EquipState::ringR,it,owner,force);
    return false;
    }

  bool deleteLater = false;
  if(flag & ITM_TORCH) {
    if(owner.weaponState()!=WeaponState::NoWeapon)
      return false;
    if(owner.toggleTorch()) {
      deleteLater = true;
      } else {
      return true;
      }
    }

  const auto& physics = Settings::physicsFlags();
  const bool deferred = ((mainflag & ITM_CAT_POTION) && physics.meleeHealInterrupt) ||
                        ((mainflag & ITM_CAT_FOOD) && physics.foodOverTime);
  if(!owner.startItemUse(*it,deferred))
    return false;

  auto* world = deleteLater ? &owner.world() : nullptr;
  const auto ownerId = deleteLater ? owner.entityId() : modkit::EntityId{};
  const auto itemUid = deleteLater ? it->uid() : modkit::ItemUid{};
  setCurrentItem(it->clsId());
  owner.beginItemUseEffect(*it);

  // The effect may change the inventory or remove its owner.
  if(world!=nullptr) {
    auto* liveOwner = world->findNpcByEntityId(ownerId);
    if(liveOwner!=nullptr && &liveOwner->inventory()==this)
      delItemByUid(itemUid,1,*liveOwner);
    }

  return true;
  }

bool Inventory::equip(size_t cls, Npc &owner, bool force) {
  Item* it=findByClass(cls);
  if(it==nullptr || it->isEquipped())
    return false;
  return useItem(it,owner,Item::NSLOT,force);
  }

void Inventory::invalidateCond(Npc &owner) {
  if(!owner.isPlayer() || equipState==nullptr)
    return; // gothic doesn't care
  auto& eq = *equipState;
  invalidateCond(eq.armor,owner);
  invalidateCond(eq.belt  ,owner);
  invalidateCond(eq.amulet,owner);
  invalidateCond(eq.ringL ,owner);
  invalidateCond(eq.ringR ,owner);
  invalidateCond(eq.melee ,owner);
  invalidateCond(eq.range ,owner);
  invalidateCond(eq.shield,owner);
  if(eq.extra!=nullptr) {
    for(auto& i:eq.extra->numslot)
      invalidateCond(i,owner);
    }
  }

void Inventory::invalidateCond(Item *&slot, Npc &owner) {
  if(slot && !slot->checkCond(owner)) {
    unequip(slot,owner);
    }
  }

void Inventory::autoEquipWeapons(Npc &owner) {
  if(owner.isMonster())
    return;
  equipBestMeleeWeapon(owner);
  equipBestRangedWeapon(owner);
  }

void Inventory::equipArmor(int32_t cls, Npc &owner) {
  if(cls<=0)
    return;
  auto it = findByClass(size_t(cls));
  if(it==nullptr)
    return;
  ++changeVersion;
  if(uint32_t(it->mainFlag()) & ITM_CAT_ARMOR){
    if(!it->isEquipped())
      use(size_t(cls),owner,Item::NSLOT,true);
    }
  }

void Inventory::equipBestArmor(Npc &owner) {
  auto a = bestArmor(owner);
  if(a!=nullptr)
    setEquipSlot(&EquipState::armor,a,owner,false);
  }

Item *Inventory::findByClass(size_t cls) {
  for(auto& i:items)
    if(i->clsId()==cls)
      return i.get();
  return nullptr;
  }

// Find the Nth item with a specific flag
// num starts at "1" for first item
Item* Inventory::findByFlags(ItmFlags f, uint32_t num) const {
  uint32_t found = 0;

  for(auto& i:items) {
    auto& itData = i->handle();
    auto  flag   = ItmFlags(itData.main_flag);
    if((flag & f)==0)
      continue;

    found++;
    if (found==num)
      return i.get();
    }
  return nullptr;
  }

Item* Inventory::bestItem(Npc &owner, ItmFlags f) {
  Item*   ret    = nullptr;
  int32_t value  = std::numeric_limits<int32_t>::min();
  int32_t damage = std::numeric_limits<int32_t>::min();

  constexpr size_t AmmoCacheCap = 8;
  struct AmmoEntry final {
    size_t cls     = 0;
    bool   present = false;
    };
  std::array<AmmoEntry, AmmoCacheCap> ammoCache{};
  size_t                              ammoCount = 0;
  std::vector<size_t>                 sortedClsIds;
  bool                                builtClsIndex = false;

  auto hasAmmo = [&](size_t munCls) -> bool {
    if(!builtClsIndex) {
      for(size_t k = 0; k < ammoCount; ++k) {
        if(ammoCache[k].cls == munCls)
          return ammoCache[k].present;
        }
      if(ammoCount < AmmoCacheCap) {
        const bool found = (findByClass(munCls) != nullptr);
        ammoCache[ammoCount++] = AmmoEntry{munCls, found};
        return found;
        }
      sortedClsIds.reserve(items.size());
      for(const auto& it : items)
        sortedClsIds.push_back(it->clsId());
      std::sort(sortedClsIds.begin(), sortedClsIds.end());
      sortedClsIds.erase(std::unique(sortedClsIds.begin(), sortedClsIds.end()), sortedClsIds.end());
      builtClsIndex = true;
      }
    return std::binary_search(sortedClsIds.begin(), sortedClsIds.end(), munCls);
    };

  for(auto& i : items) {
    auto& itData = i->handle();
    auto  flag   = ItmFlags(itData.main_flag);
    if((flag & f) == 0)
      continue;
    if(itData.damage_total < damage || (itData.damage_total == damage && itData.value <= value))
      continue;
    if(!i->checkCond(owner))
      continue;
    if(itData.munition > 0 && !hasAmmo(size_t(itData.munition)))
      continue;

    ret    = i.get();
    damage = itData.damage_total;
    value  = itData.value;
    }
  return ret;
  }

Item *Inventory::bestArmor(Npc &owner) {
  return bestItem(owner,ITM_CAT_ARMOR);
  }

Item *Inventory::bestMeleeWeapon(Npc &owner) {
  return bestItem(owner,ITM_CAT_NF);
  }

Item *Inventory::bestRangedWeapon(Npc &owner) {
  return bestItem(owner,ITM_CAT_FF);
  }

void Inventory::applyWeaponStats(Npc& owner, const Item &weapon, int sgn) {
  bool anyChange = false;
  for(size_t i=0; i<DamageType::NUM; ++i) {
    int32_t d = sgn*weapon.handle().damage[i];
    if(weapon.handle().damage_type & (1<<i))
      d += sgn*weapon.handle().damage_total;
    if(d!=0) {
      anyChange = true;
      break;
      }
    }
  if(!anyChange)
    return;
  auto& hnpc = owner.mutableHandle();
  //hnpc.damagetype = sgn>0 ? weapon.handle()->damageType : (1 << GEngineClasses::DAM_INDEX_BLUNT);
  for(size_t i=0; i<DamageType::NUM; ++i){
    hnpc.damage[i] += sgn*weapon.handle().damage[i];
    if(weapon.handle().damage_type & (1<<i)) {
      hnpc.damage[i] += sgn*weapon.handle().damage_total;
      }
    }

  // assert inconsistent plus/minus
  for(size_t i=0; i<DamageType::NUM; ++i) {
    assert(hnpc.damage[i]>=0);
    }
  }

void Inventory::sortItems() const {
  if(sorted)
    return;
  const size_t n = items.size();
  if(n <= 1) {
    sorted = true;
    return;
    }

  const auto& invCatOrder = GameHost::inst().inventoryCategoryOrder();

  struct SortEntry final {
    int                   ord      = 0;
    ItmFlags              mainFlag = ItmFlags::ITM_CAT_NONE;
    int32_t               damage   = 0;
    int32_t               value    = 0;
    size_t                negClsId = 0;
    uint64_t              uidRaw   = 0;
    std::unique_ptr<Item> item;
    };

  auto fillAndSort = [&](SortEntry* entries) {
    for(size_t i = 0; i < n; ++i) {
      auto&         it   = *items[i];
      const auto    mflg = it.mainFlag();
      const int32_t val =
          (mflg & (ItmFlags::ITM_CAT_FOOD | ItmFlags::ITM_CAT_POTION | ItmFlags::ITM_CAT_DOCS))
              ? int32_t(0)
              : it.cost();
      entries[i].ord      = orderId(mflg, invCatOrder);
      entries[i].mainFlag = mflg;
      entries[i].damage   = it.handle().damage_total;
      entries[i].value    = val;
      entries[i].negClsId = size_t(0) - it.clsId();
      entries[i].uidRaw   = it.uid().raw;
      entries[i].item     = std::move(items[i]);
      }
    std::sort(entries, entries + n, [](const SortEntry& l, const SortEntry& r) noexcept {
      if(l.ord != r.ord)
        return l.ord < r.ord;
      if(l.mainFlag != r.mainFlag)
        return l.mainFlag < r.mainFlag;
      if(l.damage != r.damage)
        return l.damage > r.damage;
      if(l.value != r.value)
        return l.value > r.value;
      if(l.negClsId != r.negClsId)
        return l.negClsId < r.negClsId;
      return l.uidRaw < r.uidRaw;
      });
    for(size_t i = 0; i < n; ++i)
      items[i] = std::move(entries[i].item);
    };

  constexpr size_t StackCap = 64;
  if(n <= StackCap) {
    std::array<SortEntry, StackCap> stackBuf;
    fillAndSort(stackBuf.data());
    } else {
    std::vector<SortEntry> heapBuf(n);
    fillAndSort(heapBuf.data());
    }
  sorted = true;
  }

bool Inventory::less(const Item &il, const Item &ir) {
  auto ordL = orderId(il);
  auto ordR = orderId(ir);

  if(ordL<ordR)
    return true;
  if(ordL>ordR)
    return false;

  int32_t lV = 0, rV = 0;
  if(il.mainFlag() & (ItmFlags::ITM_CAT_FOOD | ItmFlags::ITM_CAT_POTION | ItmFlags::ITM_CAT_DOCS)) {
    lV = 0;
    rV = 0;
    } else {
    lV = il.cost();
    rV = ir.cost();
    }

  const ItmFlags lFlag = il.mainFlag();
  const ItmFlags rFlag = ir.mainFlag();
  if(lFlag != rFlag)
    return lFlag < rFlag;
  const int32_t lDmg = il.handle().damage_total;
  const int32_t rDmg = ir.handle().damage_total;
  if(lDmg != rDmg)
    return lDmg > rDmg;
  if(lV != rV)
    return lV > rV;
  const size_t lNegCls = size_t(0) - il.clsId();
  const size_t rNegCls = size_t(0) - ir.clsId();
  if(lNegCls != rNegCls)
    return lNegCls < rNegCls;
  return il.uid().raw < ir.uid().raw;
  }

int Inventory::orderId(ItmFlags mflg, const std::vector<ItmFlags>& invCatOrder) {
  if(mflg == 0)
    return int(invCatOrder.size());
  for(size_t i = 0; i < invCatOrder.size(); ++i)
    if(mflg & invCatOrder[i])
      return int(i);
  return int(invCatOrder.size());
  }

int Inventory::orderId(const Item& i) {
  return orderId(ItmFlags(i.mainFlag()), GameHost::inst().inventoryCategoryOrder());
  }

uint8_t Inventory::slotId(Item *&slt) const {
  if(equipState==nullptr)
    return 255;
  if(&slt==&equipState->melee)
    return 1;
  if(&slt==&equipState->range)
    return 2;

  if(equipState->extra!=nullptr) {
    uint8_t id=3;
    for(auto& i:equipState->extra->numslot){
      if(&i==&slt)
        return id;
      ++id;
      }
    }

  return 255;
  }

uint32_t Inventory::indexOf(const Item *it) const {
  if(it==nullptr)
    return uint32_t(-1);
  for(size_t i=0;i<items.size();++i)
    if(items[i].get()==it)
      return uint32_t(i);
  return uint32_t(-1);
  }

Item* Inventory::itemByIndex(uint32_t index) const {
  return index<items.size() ? items[index].get() : nullptr;
  }

Item* Inventory::readPtr(Serialize& fin) {
  uint32_t index=uint32_t(-1);
  fin.read(index);
  return itemByIndex(index);
  }


