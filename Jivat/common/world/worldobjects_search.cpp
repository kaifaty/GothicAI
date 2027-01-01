#include "worldobjects.h"

#include "camera.h"
#include "gameservices.h"
#include "settings.h"
#include "utils/dbgpainter.h"
#include "world.h"
#include "world/collisionzone.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/triggers/cscamera.h"

#include <Tempest/Color>
#include <Tempest/Painter>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <type_traits>
#include <vector>

using namespace Tempest;

WorldObjects::SearchOpt::SearchOpt(float rangeMin, float rangeMax, float azi, TargetCollect collectAlgo, TargetType collectType, WorldObjects::SearchFlg flags)
  :rangeMin(rangeMin),rangeMax(rangeMax),azi(azi),collectAlgo(collectAlgo),collectType(collectType),flags(flags) {
  }

bool WorldObjects::isTargeted(Npc& dst) {
  if(!npcPoliciesRebuild) {
    for(auto* npc:npcNear)
      if(isTargetedBy(*npc,dst))
        return true;
    return false;
    }
  for(auto& i:npcArr)
    if(isTargetedBy(*i,dst))
      return true;
  return false;
  }

bool WorldObjects::isTargetedBy(Npc& npc, Npc& dst) {
  if(npc.target()!=&dst)
    return false;
  if(npc.processPolicy()!=NpcProcessPolicy::AiNormal || npc.weaponState()==WeaponState::NoWeapon)
    return false;
  if(!npc.isAttack())
    return false;
  return true;
  }

Npc *WorldObjects::findHero() {
  if(heroCache!=nullptr && heroCache->processPolicy()==NpcProcessPolicy::Player)
    return heroCache;
  heroCache = nullptr;
  for(auto& i:npcArr){
    if(i->processPolicy()==NpcProcessPolicy::Player) {
      heroCache = i.get();
      return heroCache;
      }
    }
  return nullptr;
  }

void WorldObjects::NpcInstanceIndex::clear() noexcept {
  bySymbol.clear();
  indexedCount = 0;
  dirty        = true;
  }

void WorldObjects::NpcInstanceIndex::onAppend(uint32_t sym, Npc* npc) {
  if(dirty || npc==nullptr)
    return;
  auto& b = bySymbol[sym];
  if(b.first==nullptr)
    b.first = npc;
  else
    b.extra.push_back(npc);
  ++indexedCount;
  }

void WorldObjects::NpcInstanceIndex::onPopTail(uint32_t sym, const Npc* npc) {
  if(dirty)
    return;
  auto it = bySymbol.find(sym);
  if(it==bySymbol.end()) {
    dirty = true;
    return;
    }
  auto& b = it->second;
  if(!b.extra.empty()) {
    if(b.extra.back()==npc) {
      b.extra.pop_back();
      if(indexedCount>0)
        --indexedCount;
      return;
      }
    } else if(b.first==npc) {
    bySymbol.erase(it);
    if(indexedCount>0)
      --indexedCount;
    return;
    }
  dirty = true;
  }

void WorldObjects::NpcInstanceIndex::onErase(uint32_t sym, const Npc* npc) {
  if(dirty)
    return;
  auto it = bySymbol.find(sym);
  if(it==bySymbol.end()) {
    dirty = true;
    return;
    }
  auto& b = it->second;
  if(b.first==npc) {
    if(b.extra.empty()) {
      bySymbol.erase(it);
      } else if(b.extra.size()>MaxIncrementalShift) {
      dirty = true;
      return;
      } else {
      b.first = b.extra.front();
      b.extra.erase(b.extra.begin());
      }
    if(indexedCount>0)
      --indexedCount;
    return;
    }
  if(b.extra.size()>MaxIncrementalShift) {
    dirty = true;
    return;
    }
  auto eit = std::find(b.extra.begin(),b.extra.end(),npc);
  if(eit!=b.extra.end()) {
    b.extra.erase(eit);
    if(indexedCount>0)
      --indexedCount;
    return;
    }
  dirty = true;
  }

void WorldObjects::NpcInstanceIndex::rebuild(const std::vector<std::unique_ptr<Npc>>& arr) {
  dirty        = true;
  indexedCount = 0;
  bySymbol.clear();
  bySymbol.reserve(std::min<size_t>(arr.size(),4096u));
  for(const auto& ptr : arr) {
    Npc* npc = ptr.get();
    if(npc==nullptr)
      continue;
    auto& b = bySymbol[npc->instanceSymbol()];
    if(b.first==nullptr)
      b.first = npc;
    else
      b.extra.push_back(npc);
    }
  indexedCount = arr.size();
  dirty        = false;
  }

Npc* WorldObjects::NpcInstanceIndex::find(uint32_t sym, size_t n) const noexcept {
  const auto it = bySymbol.find(sym);
  if(it==bySymbol.end())
    return nullptr;
  const auto& b = it->second;
  if(n==0)
    return b.first;
  const size_t extraIdx = n - 1u;
  return extraIdx < b.extra.size() ? b.extra[extraIdx] : nullptr;
  }

void WorldObjects::ItemInstanceIndex::clear() noexcept {
  byClass.clear();
  indexedCount = 0;
  dirty        = true;
  }

void WorldObjects::ItemInstanceIndex::onAppend(size_t clsId, Item* it) {
  if(dirty || it==nullptr)
    return;
  auto& b = byClass[clsId];
  if(b.first==nullptr)
    b.first = it;
  else
    b.extra.push_back(it);
  ++indexedCount;
  }

void WorldObjects::ItemInstanceIndex::onSwapPop(size_t removedCls, const Item* removed, size_t swappedCls, Item* swapped) {
  if(dirty)
    return;
  auto it = byClass.find(removedCls);
  if(it==byClass.end()) {
    dirty = true;
    return;
    }
  {
    auto& b = it->second;
    if(swapped==nullptr) {
      // Tail removal from itemArr: removed must be the last entry in its bucket (O(1) regardless of bucket size).
      if(!b.extra.empty()) {
        if(b.extra.back()!=removed) {
          dirty = true;
          return;
          }
        b.extra.pop_back();
        } else if(b.first==removed) {
        byClass.erase(it);
        } else {
        dirty = true;
        return;
        }
      if(indexedCount>0)
        --indexedCount;
      return;
      }
    if(b.first==removed) {
      if(b.extra.empty()) {
        byClass.erase(it);
        } else if(b.extra.size()>MaxIncrementalShift) {
        dirty = true;
        return;
        } else {
        b.first = b.extra.front();
        b.extra.erase(b.extra.begin());
        }
      } else {
      if(b.extra.size()>MaxIncrementalShift) {
        dirty = true;
        return;
        }
      auto eit = std::find(b.extra.begin(),b.extra.end(),removed);
      if(eit==b.extra.end()) {
        dirty = true;
        return;
        }
      b.extra.erase(eit);
      }
  }
  if(indexedCount>0)
    --indexedCount;

  auto sit = byClass.find(swappedCls);
  if(sit==byClass.end()) {
    dirty = true;
    return;
    }
  auto& sb = sit->second;
  if(sb.extra.empty()) {
    if(sb.first!=swapped)
      dirty = true;
    return;
    }
  if(sb.extra.back()!=swapped || sb.extra.size()>MaxIncrementalShift) {
    dirty = true;
    return;
    }
  // `swapped` moved from lastIdx down to a smaller itemArrIdx; shift it left to keep ascending itemArrIdx order.
  dirty = true;
  const uint32_t newIdx = swapped->itemArrIdx;
  sb.extra.pop_back();
  if(newIdx < sb.first->itemArrIdx) {
    sb.extra.insert(sb.extra.begin(),sb.first);
    sb.first = swapped;
    } else {
    auto pos = std::lower_bound(sb.extra.begin(),sb.extra.end(),newIdx,
                                [](const Item* item, uint32_t idx) { return item->itemArrIdx < idx; });
    sb.extra.insert(pos,swapped);
    }
  dirty = false;
  }

void WorldObjects::ItemInstanceIndex::rebuild(const std::vector<std::unique_ptr<Item>>& arr) {
  dirty        = true;
  indexedCount = 0;
  byClass.clear();
  byClass.reserve(std::min<size_t>(arr.size(),4096u));
  for(const auto& ptr : arr) {
    Item* it = ptr.get();
    if(it==nullptr)
      continue;
    auto& b = byClass[it->clsId()];
    if(b.first==nullptr)
      b.first = it;
    else
      b.extra.push_back(it);
    }
  indexedCount = arr.size();
  dirty        = false;
  }

Item* WorldObjects::ItemInstanceIndex::find(size_t clsId, size_t n) const noexcept {
  const auto it = byClass.find(clsId);
  if(it==byClass.end())
    return nullptr;
  const auto& b = it->second;
  if(n==0)
    return b.first;
  const size_t extraIdx = n - 1u;
  return extraIdx < b.extra.size() ? b.extra[extraIdx] : nullptr;
  }

Npc *WorldObjects::findNpcByInstance(size_t instance, size_t n) {
  if(instance>size_t(uint32_t(-1)))
    return nullptr;
  if(npcInstanceIndex.dirty || npcInstanceIndex.indexedCount!=npcArr.size())
    npcInstanceIndex.rebuild(npcArr);
  return npcInstanceIndex.find(uint32_t(instance),n);
  }

Item* WorldObjects::findItemByInstance(size_t instance, size_t n) {
  if(itemInstanceIndex.dirty || itemInstanceIndex.indexedCount!=itemArr.size())
    itemInstanceIndex.rebuild(itemArr);
  return itemInstanceIndex.find(instance,n);
  }

void WorldObjects::detectNpcNear(const std::function<void(Npc&)>& f) {
  for(auto& i:npcNear)
    if(!i->inTransit())
      f(*i);
  }

void WorldObjects::detectItem(const float x, const float y, const float z,
                              const float r, const std::function<void(Item&)>& f) {
  if(!(r>0.f) || items.size()==0)
    return;
  const Vec3 center(x,y,z);
  const float maxDist=r*r;
  std::vector<Item*> localNearby;
  struct DetectItemsScratchGuard final {
    WorldObjects& self;
    bool          owns;
    ~DetectItemsScratchGuard() noexcept {
      if(owns) {
        self.detectItemHitsScratch.clear();
        self.detectItemHitsInUse = false;
        }
      }
    };
  const bool useMemberScratch = !detectItemHitsInUse;
  if(useMemberScratch) {
    detectItemHitsInUse = true;
    detectItemHitsScratch.clear();
    }
  DetectItemsScratchGuard scratchGuard{*this,useMemberScratch};
  auto& nearby = useMemberScratch ? detectItemHitsScratch : localNearby;
  items.find(center,r,[&](Item& item) {
    const auto qDist = (item.position()-center).quadLength();
    if(qDist<maxDist)
      nearby.push_back(&item);
    });
  // Spell callbacks can create bodies and invalidate this same spatial index.
  for(auto* item:nearby)
    f(*item);
  }

Interactive* WorldObjects::validateInteractive(Interactive *def) {
  if(def==nullptr)
    return nullptr;
  if(interactiveObj.size()<=PtrValidSet<Interactive>::SmallThreshold) {
    if(interactiveValidSet.dirty && !interactiveValidSet.slots.empty())
      interactiveValidSet.clear();
    return std::find(interactiveObj.begin(),interactiveObj.end(),def)!=interactiveObj.end() ? def : nullptr;
    }
  if(interactiveValidSet.dirty)
    interactiveValidSet.rebuild(interactiveObj.size(),[&](size_t i){ return interactiveObj[i]; });
  return interactiveValidSet.contains(def) ? def : nullptr;
  }

Npc *WorldObjects::validateNpc(Npc *def) {
  if(def==nullptr)
    return nullptr;
  if(npcArr.size()<=NpcPtrIndex::SmallThreshold) {
    if(!npcValidSet.slots.empty()) {
      npcValidSet.slots.clear();
      npcValidSet.count = 0;
      }
    npcValidSet.dirty = false;
    for(auto& i:npcArr)
      if(i.get()==def)
        return def;
    return nullptr;
    }
  if(npcValidSet.dirty)
    rebuildNpcPtrIndex();
  return npcValidSet.contains(def) ? def : nullptr;
  }

Item *WorldObjects::validateItem(Item *def) {
  return items.hasObject(def) ? def : nullptr;
  }

bool WorldObjects::testFocusNpc(const Npc &pl, Npc* def, const SearchOpt& opt) {
  if(def && testObj(*def,pl,opt))
    return true;
  return false;
  }

Interactive* WorldObjects::findInteractive(const Npc &pl, Interactive* def, const SearchOpt& opt) {
  def = validateInteractive(def);
  if(def && testObj(*def,pl,opt))
    return def;
  if(owner.physic()==nullptr)
    return nullptr;
  if(!bool(opt.collectType&TARGET_TYPE_ALL))
    return nullptr;

  Interactive* ret  = nullptr;
  float        rlen = opt.rangeMax*opt.rangeMax;
  nearbyInteractions(pl.position(),opt.rangeMax,[&](Interactive& n){
    float nlen = rlen;
    if(testObj(n,pl,opt,nlen)){
      rlen = nlen;
      ret  = &n;
      }
    });
  return ret;
  }

Npc* WorldObjects::findNpcNear(const Npc& pl, Npc* def, const SearchOpt& opt) {
  def = validateNpc(def);
  if(def) {
    auto xopt  = opt;
    xopt.flags = SearchFlg(xopt.flags | SearchFlg::NoAngle | SearchFlg::NoRay);
    if(def && testObj(*def,pl,xopt))
      return def;
    }
  auto r = findObj(npcNear,pl,opt);
  if(r!=nullptr && (!Settings::options().hideFocus || !r->isDead() ||
                     r->inventory().iterator(Inventory::T_Ransack).isValid()))
    return r;
  return nullptr;
  }

Item *WorldObjects::findItem(const Npc &pl, Item *def, const SearchOpt& opt) {
  def = validateItem(def);
  if(def && testObj(*def,pl,opt))
    return def;
  if(owner.physic()==nullptr)
    return nullptr;
  if(!bool(opt.collectType&(TARGET_TYPE_ALL|TARGET_TYPE_ITEMS)))
    return nullptr;

  Item* ret  = nullptr;
  float rlen = opt.rangeMax*opt.rangeMax;
  items.find(pl.position(),opt.rangeMax,[&](Item& n){
    float nlen = rlen;
    if(testObj(n,pl,opt,nlen)){
      rlen = nlen;
      ret  = &n;
      }
    return false;
    });
  return ret;
  }

void WorldObjects::marchInteractives(DbgPainter &p) const {
  static bool ddraw=false;
  if(!ddraw)
    return;
  for(auto& i:interactiveObj) {
    auto m = p.mvp;
    m.mul(i->transform());

    float x=0,y=0,z=0;
    m.project(x,y,z);

    if(z<0.f || z>1.f)
      continue;

    x = (0.5f*x+0.5f)*float(p.w);
    y = (0.5f*y+0.5f)*float(p.h);

    p.setBrush(Tempest::Color(1,1,1,1));
    p.painter.drawRect(int(x),int(y),1,1);

    i->marchInteractives(p);
    }
  }

void WorldObjects::marchCsCameras(DbgPainter& p) const {
  for(auto& i:triggers)
    if(auto c = dynamic_cast<CsCamera*>(i)) {
      c->debugDraw(p);
      }
  }

void WorldObjects::drawMeleeShadow(DbgPainter& p) const {
  for(auto& i:npcNear)
    i->drawMeleeShadow(p,owner.tickCount());
  }

void WorldObjects::drawVobBoxNpcNear(DbgPainter& p) const {
  for(auto& i:npcNear)
    i->drawVobBox(p);

  auto camera = GameServices::inst().camera();
  const float nearDist = 3000*3000;
  for(auto& i:interactiveObj) {
    auto bbox = i->bBox();
    auto pos  = (bbox[0]+bbox[1])*0.5f;
    if((pos-camera->originLwc()).quadLength() > nearDist)
      continue;
    i->drawVobBox(p);
    }

  for(auto& i:items) {
    auto pos = i->midPosition();
    if((pos-camera->originLwc()).quadLength() > nearDist)
      continue;
    i->drawVobBox(p);
    }

  for(auto& i:collisionZn) {
    if(i==nullptr)
      continue;
    auto pos = i->position();
    if((pos-camera->originLwc()).quadLength() > nearDist)
      continue;
    i->drawVobBox(p);
    }
  }

template<class T>
static T& deref(std::unique_ptr<T>& x){ return *x; }

template<class T>
static T& deref(T* x){ return *x; }

template<class T>
static T& deref(T& x){ return x; }

template<class T>
static bool checkFlag(T&,WorldObjects::SearchFlg){ return true; }

static bool checkFlag(Npc& n,WorldObjects::SearchFlg f){
  if(n.handle().no_focus)
    return false;
  if(bool(f&WorldObjects::NoDeath) && n.isDead())
    return false;
  if(bool(f&WorldObjects::NoUnconscious) && n.isUnconscious())
    return false;
  return true;
  }

static bool checkFlag(Interactive& i,WorldObjects::SearchFlg f){
  if(bool(f&WorldObjects::FcOverride) && !i.overrideFocus())
    return false;
  return true;
  }

template<class T>
static bool checkTargetType(T&, TargetType) { return true; }

static bool checkTargetType(Npc& n, TargetType t) {
  return n.isTargetableBySpell(t);
  }

template<class T>
static bool canSee(const Npc&,const T&){ return true; }

static bool canSee(const Npc& pl, const Npc& n){
  return pl.canSeeNpc(n,true) || pl.canSeeNpcOverEdge(n);
  }

static bool canSee(const Npc& pl, const Interactive& n){
  return n.canSeeNpc(pl,true);
  }

static bool canSee(const Npc& pl, const Item& n){
  return pl.canSeeItem(n,true);
  }

template<class T>
auto WorldObjects::findObj(T &src,const Npc &pl, const SearchOpt& opt) -> typename std::remove_reference<decltype(src[0])>::type {
  typename std::remove_reference<decltype(src[0])>::type ret=nullptr;
  float rlen = opt.rangeMax*opt.rangeMax;
  if(owner.physic()==nullptr)
    return nullptr;

  if(opt.collectAlgo==TARGET_COLLECT_NONE || opt.collectAlgo==TARGET_COLLECT_CASTER)
    return nullptr;

  for(auto& n:src){
    float nlen = rlen;
    if(testObj(n,pl,opt,nlen)){
      rlen = nlen;
      ret = n;
      }
    }
  return ret;
  }

template<class T>
bool WorldObjects::testObj(T &src, const Npc &pl, const WorldObjects::SearchOpt &opt) {
  float rlen = opt.rangeMax*opt.rangeMax;
  return testObj(src,pl,opt,rlen);
  }

template<class T>
bool WorldObjects::testObj(T &src, const Npc &pl, const WorldObjects::SearchOpt &opt,float& rlen){
  const float qmax  = opt.rangeMax*opt.rangeMax;
  const float qmin  = opt.rangeMin*opt.rangeMin;
  const float plAng = pl.rotationRad();
  const float ang   = float(std::cos(double(opt.azi)*M_PI/180.0));

  auto& npc=deref(src);
  if(reinterpret_cast<void*>(&npc)==reinterpret_cast<const void*>(&pl))
    return false;

  if(!checkFlag(npc,opt.flags))
    return false;
  if(!checkTargetType(npc,opt.collectType))
    return false;

  float l = pl.qDistTo(npc);
  if(l>qmax || l<qmin)
    return false;

  auto pos   = npc.position();
  auto dpos  = pos - pl.position();
  auto angle = std::atan2(dpos.z,dpos.x);

  if(std::cos(plAng-angle)<ang && !bool(opt.flags&SearchFlg::NoAngle))
    return false;

  l = std::sqrt(l);
  if(l<rlen && (bool(opt.flags&SearchFlg::NoRay) || canSee(pl,npc))){
    rlen=l;
    return true;
    }
  return false;
  }
