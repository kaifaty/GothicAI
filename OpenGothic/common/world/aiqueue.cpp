#include "aiqueue.h"
#include <algorithm>
#include <cassert>
#include "npcactivityprobe.h"

#include <limits>
#include "game/gamehost.h"
#include "game/serialize.h"
#include "world/world.h"
#include "world/waypoint.h"

AiQueue::AiQueue() = default;

void AiQueue::ensureCapacity(size_t needed) {
  if(needed<=buf.size())
    return;
  size_t cap = std::max<size_t>(4,buf.size());
  while(cap<needed)
    cap *= 2;
  std::vector<AiAction> next(cap);
  for(uint32_t i=0; i<count; ++i)
    next[i] = std::move(at(i));
  buf  = std::move(next);
  head = 0;
  }

void AiQueue::save(Serialize& fout, const World& world) const {
  fout.write(count);
  for(uint32_t idx=0; idx<count; ++idx){
    const auto& i = at(idx);
    fout.write(uint32_t(i.act));
    fout.write(i.target,i.victim);
    int i1=i.i1;
    if(i.act==AI_GoToPoint && i.point && (!i.s0.empty() || i.i1==AiAction::ExternalPointWalk)) {
      // A selected guard post is saved before the walk has a GoTo::pos. i1 is unused by GoToPoint.
      int ordinal=0;
      world.forEachWayPoint([&](const WayPoint& p) {
        if(!p.isFreePoint() || p.name!=i.point->name)
          return;
        ++ordinal;
        if(&p==i.point)
          i1=ordinal;
        });
      }
    fout.write(i.point,i.func,i.i0,i1,i.s0);
    if(i.act==AI_PrintScreen)
      fout.write(i.i2,i.s1);
    }
  }

void AiQueue::loadElements(uint32_t sz, Serialize& fin, const World& world) {
  ensureCapacity(sz);
  count = sz;
  for(uint32_t idx=0; idx<sz; ++idx) {
    auto& i = buf[idx];
    i.nativeCombatTarget = nullptr;
    i.physicsNoiseState = false;
    fin.read(reinterpret_cast<uint32_t&>(i.act));
    fin.read(i.target,i.victim);
    fin.read(i.point,i.func,i.i0,i.i1,i.s0);
    if(i.act==AI_GoToPoint)
      i.activity=!i.s0.empty() || i.i1==AiAction::SavedGuardCommand;
    else
      i.activity=i.i1==AiAction::SavedGuardCommand &&
                 (i.act==AI_StandUp || i.act==AI_AlignToFp || i.act==AI_AlignToWp || i.act==AI_PlayAnim || i.act==AI_PlayAnimBs);
    if(i.act==AI_GoToPoint && i.point && i.i1>0) {
      const auto& name=i.point->name;
      int ordinal=0;
      i.point=nullptr;
      world.forEachWayPoint([&](const WayPoint& p) {
        if(p.isFreePoint() && p.name==name && ++ordinal==i.i1)
          i.point=&p;
        });
      i.i1=i.activity ? AiAction::SavedGuardCommand : AiAction::ExternalPointWalk;
      }
    if(i.act==AI_PrintScreen)
      fin.read(i.i2,i.s1);
    }
  }

void AiQueue::load(Serialize& fin, const World& world) {
  clear();
  uint32_t sz = 0;
  fin.read(sz);
  if(sz==0)
    return;
  loadElements(sz,fin,world);
  }

void AiQueue::saveLazy(const std::unique_ptr<AiQueue>& src, Serialize& fout, const World& world) {
  if(src)
    src->save(fout,world); else
    fout.write(uint32_t(0));
  }

void AiQueue::loadLazy(std::unique_ptr<AiQueue>& dst, Serialize& fin, const World& world) {
  uint32_t sz = 0;
  fin.read(sz);
  if(sz==0) {
    dst.reset();
    return;
    }
  if(!dst)
    dst = std::make_unique<AiQueue>(); else
    dst->clear();
  dst->loadElements(sz,fin,world);
  }

void AiQueue::clear() {
  buf.clear();
  head     = 0;
  count    = 0;
  itemRefs = 0;
  }

void AiQueue::pushBack(AiAction&& a, const Npc* actor) {
  if(auto* probe=NpcActivityProbe::instance; probe && actor) probe->queued(actor,a);
  if(count>0) {
    auto& back = at(count-1);
    if(back.act==AI_LookAtNpc && a.act==AI_LookAtNpc) {
      if(back.item!=nullptr)
        --itemRefs;
      if(a.item!=nullptr)
        ++itemRefs;
      back = std::move(a);
      return;
      }
    }
  ensureCapacity(size_t(count)+1);
  if(a.item!=nullptr) [[unlikely]]
    ++itemRefs;
  buf[(head + count) & uint32_t(buf.size()-1)] = std::move(a);
  ++count;
  }

void AiQueue::pushFront(AiQueue::AiAction&& a) {
  if(a.act!=AI_PrintScreen) {
    assert(a.i2==0);
    assert(a.s1.empty());
    }
  ensureCapacity(size_t(count)+1);
  if(a.item!=nullptr) [[unlikely]]
    ++itemRefs;
  const uint32_t mask = uint32_t(buf.size()-1);
  head = (head - 1u) & mask;
  buf[head] = std::move(a);
  ++count;
  }

AiQueue::AiAction AiQueue::pop() {
  assert(count>0);
  const uint32_t mask = uint32_t(buf.size()-1);
  auto act = std::move(buf[head]);
  if(act.item!=nullptr) [[unlikely]]
    --itemRefs;
  buf[head] = {};
  head = (head + 1u) & mask;
  --count;
  if(count==0)
    head = 0;
  return act;
  }

void AiQueue::removeActivity() {
  uint32_t write = 0;
  for(uint32_t i=0; i<count; ++i) {
    if(!at(i).activity) {
      if(write!=i)
        at(write) = std::move(at(i));
      ++write;
      } else if(at(i).item!=nullptr) {
      --itemRefs;
      }
    }
  for(uint32_t i=write; i<count; ++i)
    at(i) = {};
  count = write;
  if(count==0)
    head = 0;
  }

AiQueue::AiAction AiQueue::popPhysicsNoiseState() {
  for(uint32_t i=0; i<count; ++i) {
    if(at(i).act!=AI_StartState || !at(i).physicsNoiseState)
      continue;
    auto act = std::move(at(i));
    if(act.item!=nullptr)
      --itemRefs;
    for(uint32_t j=i+1; j<count; ++j)
      at(j-1) = std::move(at(j));
    at(count-1) = {};
    --count;
    if(count==0)
      head = 0;
    return act;
    }
  return {};
  }

int AiQueue::aiOutputOrderId() const {
  int v = std::numeric_limits<int>::max();
  for(uint32_t idx=0; idx<count; ++idx) {
    const auto& i = at(idx);
    if(i.i0<v && (i.act==AI_Output || i.act==AI_OutputSvm || i.act==AI_OutputSvmOverlay || i.act==AI_StopProcessInfo))
      v = i.i0;
    }
  return v;
  }

bool AiQueue::hasItemUse() const {
  for(uint32_t idx=0; idx<count; ++idx)
    if(at(idx).act==AI_UseItem)
      return true;
  return false;
  }

bool AiQueue::hasMovement() const {
  for(uint32_t idx=0; idx<count; ++idx) {
    const auto act = at(idx).act;
    if(act==AI_GoToPoint || act==AI_GoToNextFp || act==AI_GoToNpc || act==AI_GotoItem || act==AI_Teleport)
      return true;
    }
  return false;
  }

bool AiQueue::nativeCombatOnly(const Npc* target) const {
  if(target==nullptr)
    return false;
  for(uint32_t idx=0; idx<count; ++idx) {
    const auto& action = at(idx);
    if(action.nativeCombatTarget!=target)
      return false;
    switch(action.act) {
      case AI_Attack:
      case AI_Wait:
        break;
      case AI_GoToNpc:
      case AI_TurnToNpc:
        if(action.target==target)
          break;
        [[fallthrough]];
      default:
        return false;
      }
    }
  return true;
  }

void AiQueue::onWldItemRemoved(const Item& itm) {
  if(itemRefs==0)
    return;
  for(uint32_t idx=0; idx<count; ++idx) {
    if(at(idx).item==&itm) {
      at(idx).item = nullptr;
      --itemRefs;
      if(itemRefs==0)
        break;
      }
    }
  }

AiQueue::AiAction AiQueue::aiLookAt(const WayPoint* to) {
  AiAction a;
  a.act    = AI_LookAt;
  a.point = to;
  return a;
  }

AiQueue::AiAction AiQueue::aiLookAtNpc(Npc* other) {
  AiAction a;
  a.act    = AI_LookAtNpc;
  a.target = other;
  return a;
  }

AiQueue::AiAction AiQueue::aiStopLookAt() {
  AiAction a;
  a.act = AI_StopLookAt;
  return a;
  }

AiQueue::AiAction AiQueue::aiRemoveWeapon() {
  AiAction a;
  a.act = AI_RemoveWeapon;
  return a;
  }

AiQueue::AiAction AiQueue::aiTurnAway(Npc *other) {
  AiAction a;
  a.act    = AI_TurnAway;
  a.target = other;
  return a;
  }

AiQueue::AiAction AiQueue::aiTurnToNpc(Npc *other) {
  AiAction a;
  a.act    = AI_TurnToNpc;
  a.target = other;
  return a;
  }

AiQueue::AiAction AiQueue::aiWhirlToNpc(Npc *other) {
  AiAction a;
  a.act    = AI_WhirlToNpc;
  a.target = other;
  return a;
  }

AiQueue::AiAction AiQueue::aiGoToNpc(Npc *other, int distance) {
  AiAction a;
  a.act    = AI_GoToNpc;
  a.target = other;
  a.i0     = distance;
  return a;
  }

AiQueue::AiAction AiQueue::aiGoToNextFp(std::string_view fp) {
  AiAction a;
  a.act = AI_GoToNextFp;
  a.s0  = fp;
  return a;
  }

AiQueue::AiAction AiQueue::aiStartState(ScriptFn stateFn, int behavior, Npc* other, Npc* victim, std::string_view wp) {
  AiAction a;
  a.act    = AI_StartState;
  a.func   = stateFn;
  a.i0     = behavior;
  a.s0     = wp;
  a.target = other;
  a.victim = victim;
  return a;
  }

AiQueue::AiAction AiQueue::aiPlayAnim(std::string_view ani) {
  AiAction a;
  a.act  = AI_PlayAnim;
  a.s0   = ani;
  return a;
  }

AiQueue::AiAction AiQueue::aiPlayAnimBs(std::string_view ani, BodyState bs) {
  AiAction a;
  a.act  = AI_PlayAnimBs;
  a.s0   = ani;
  a.i0   = int(bs);
  return a;
  }

AiQueue::AiAction AiQueue::aiWait(uint64_t dt) {
  AiAction a;
  a.act  = AI_Wait;
  a.i0   = int(dt);
  return a;
  }

AiQueue::AiAction AiQueue::aiStandup() {
  AiAction a;
  a.act = AI_StandUp;
  return a;
  }

AiQueue::AiAction AiQueue::aiStandupQuick() {
  AiAction a;
  a.act = AI_StandUpQuick;
  return a;
  }

AiQueue::AiAction AiQueue::aiGoToPoint(const WayPoint& to) {
  AiAction a;
  a.act   = AI_GoToPoint;
  a.point = &to;
  return a;
  }

AiQueue::AiAction AiQueue::aiEquipArmor(int32_t id) {
  AiAction a;
  a.act = AI_EquipArmor;
  a.i0  = id;
  return a;
  }

AiQueue::AiAction AiQueue::aiEquipBestArmor() {
  AiAction a;
  a.act = AI_EquipBestArmor;
  return a;
  }

AiQueue::AiAction AiQueue::aiEquipBestMeleeWeapon() {
  AiAction a;
  a.act = AI_EquipMelee;
  return a;
  }

AiQueue::AiAction AiQueue::aiEquipBestRangedWeapon() {
  AiAction a;
  a.act = AI_EquipRange;
  return a;
  }

AiQueue::AiAction AiQueue::aiUseMob(std::string_view name, int st) {
  AiAction a;
  a.act = AI_UseMob;
  a.s0  = name;
  a.i0  = st;
  return a;
  }

AiQueue::AiAction AiQueue::aiUseItem(int32_t id) {
  AiAction a;
  a.act = AI_UseItem;
  a.i0  = id;
  return a;
  }

AiQueue::AiAction AiQueue::aiUseItemToState(int32_t id, int32_t state) {
  AiAction a;
  a.act  = AI_UseItemToState;
  a.i0   = id;
  a.i1   = state;
  return a;
  }

AiQueue::AiAction AiQueue::aiTeleport(const WayPoint &to) {
  AiAction a;
  a.act   = AI_Teleport;
  a.point = &to;
  return a;
  }

AiQueue::AiAction AiQueue::aiDrawWeapon() {
  AiAction a;
  a.act = AI_DrawWeapon;
  return a;
  }

AiQueue::AiAction AiQueue::aiReadyMeleeWeapon() {
  AiAction a;
  a.act = AI_DrawWeaponMelee;
  return a;
  }

AiQueue::AiAction AiQueue::aiReadyRangedWeapon() {
  AiAction a;
  a.act = AI_DrawWeaponRange;
  return a;
  }

AiQueue::AiAction AiQueue::aiReadySpell(int32_t spell,int32_t mana) {
  AiAction a;
  a.act = AI_DrawSpell;
  a.i0  = spell;
  a.i1  = mana;
  return a;
  }

AiQueue::AiAction AiQueue::aiAttack() {
  AiAction a;
  a.act = AI_Attack;
  return a;
  }

AiQueue::AiAction AiQueue::aiFlee() {
  AiAction a;
  a.act = AI_Flee;
  return a;
  }

AiQueue::AiAction AiQueue::aiDodge() {
  AiAction a;
  a.act = AI_Dodge;
  return a;
  }

AiQueue::AiAction AiQueue::aiUnEquipWeapons() {
  AiAction a;
  a.act = AI_UnEquipWeapons;
  return a;
  }

AiQueue::AiAction AiQueue::aiUnEquipArmor() {
  AiAction a;
  a.act = AI_UnEquipArmor;
  return a;
  }

AiQueue::AiAction AiQueue::aiProcessInfo(Npc &other) {
  AiAction a;
  a.act    = AI_ProcessInfo;
  a.target = &other;
  return a;
  }

AiQueue::AiAction AiQueue::aiOutput(Npc& to, std::string_view  text, int order) {
  AiAction a;
  a.act    = AI_Output;
  a.s0     = text;
  a.target = &to;
  a.i0     = order;
  return a;
  }

AiQueue::AiAction AiQueue::aiOutputSvm(Npc &to, std::string_view  text, int order) {
  AiAction a;
  a.act    = AI_OutputSvm;
  a.s0     = text;
  a.target = &to;
  a.i0     = order;
  return a;
  }

AiQueue::AiAction AiQueue::aiOutputSvmOverlay(Npc &to, std::string_view  text, int order) {
  AiAction a;
  a.act    = AI_OutputSvmOverlay;
  a.s0     = text;
  a.target = &to;
  a.i0     = order;
  return a;
  }

AiQueue::AiAction AiQueue::aiStopProcessInfo(int order) {
  AiAction a;
  a.act = AI_StopProcessInfo;
  a.i0  = order;
  return a;
  }

AiQueue::AiAction AiQueue::aiContinueRoutine() {
  AiAction a;
  a.act = AI_ContinueRoutine;
  return a;
  }

AiQueue::AiAction AiQueue::aiAlignToFp() {
  AiAction a;
  a.act = AI_AlignToFp;
  return a;
  }

AiQueue::AiAction AiQueue::aiAlignToWp() {
  AiAction a;
  a.act = AI_AlignToWp;
  return a;
  }

AiQueue::AiAction AiQueue::aiSetNpcsToState(ScriptFn func, int32_t radius) {
  AiAction a;
  a.act  = AI_SetNpcsToState;
  a.func = func;
  a.i0   = radius;
  return a;
  }

AiQueue::AiAction AiQueue::aiSetWalkMode(WalkBit w) {
  AiAction a;
  a.act  = AI_SetWalkMode;
  a.i0   = int(w);
  return a;
  }

AiQueue::AiAction AiQueue::aiFinishingMove(Npc &other) {
  AiAction a;
  a.act    = AI_FinishingMove;
  a.target = &other;
  return a;
  }

AiQueue::AiAction AiQueue::aiTakeItem(Item& item) {
  AiAction a;
  a.act  = AI_TakeItem;
  a.item = &item;
  return a;
  }

AiQueue::AiAction AiQueue::aiGotoItem(Item& item) {
  AiAction a;
  a.act  = AI_GotoItem;
  a.item = &item;
  return a;
  }

AiQueue::AiAction AiQueue::aiPointAt(const WayPoint& to) {
  AiAction a;
  a.act   = AI_PointAt;
  a.point = &to;
  return a;
  }

AiQueue::AiAction AiQueue::aiPointAtNpc(Npc& other) {
  AiAction a;
  a.act    = AI_PointAtNpc;
  a.target = &other;
  return a;
  }

AiQueue::AiAction AiQueue::aiStopPointAt() {
  AiAction a;
  a.act    = AI_StopPointAt;
  return a;
  }

AiQueue::AiAction AiQueue::aiPrintScreen(int time, std::string_view font, int x,int y, std::string_view msg) {
  AiAction a;
  a.act    = AI_PrintScreen;
  a.i0     = x;
  a.i1     = y;
  a.s0     = msg;
  a.i2     = time;
  a.s1     = font;
  return a;
  }

const char* AiQueue::actionName(uint32_t act) {
  static const char* names[] = {
    "None","LookAtNpc","StopLookAt","RemoveWeapon","TurnToNpc","GoToNpc","GoToNextFp","GoToPoint",
    "StartState","PlayAnim","PlayAnimBs","Wait","StandUp","StandUpQuick","EquipArmor","EquipBestArmor",
    "EquipMelee","EquipRange","UseMob","UseItem","UseItemToState","Teleport","DrawWeaponMelee",
    "DrawWeaponRange","DrawSpell","Attack","Flee","Dodge","UnEquipWeapons","UnEquipArmor","Output",
    "OutputSvm","OutputSvmOverlay","ProcessInfo","StopProcessInfo","ContinueRoutine","AlignToFp",
    "AlignToWp","SetNpcsToState","SetWalkMode","FinishingMove","DrawWeapon","TakeItem","GotoItem",
    "PointAtNpc","PointAt","StopPointAt","PrintScreen","LookAt","WhirlToNpc","TurnAway",
    };
  return act<sizeof(names)/sizeof(names[0]) ? names[act] : "?";
  }
