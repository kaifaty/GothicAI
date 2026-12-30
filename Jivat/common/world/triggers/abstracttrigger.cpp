#include "abstracttrigger.h"

#include <Tempest/Log>

#include "asset/worldtypes.h"

#include "physics/dynamicworld.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "world/staticobjects.h"
#include "game/serialize.h"

using namespace Tempest;

SignalReceiver::SignalReceiver(World& world,WorldEntities::Mechanism* state,bool isMover,bool camera)
  :mover(isMover),ignoreActors(isMover || camera),callback(this),owner(world),logic(state) {
  if(!logic) {
    localLogic=std::make_unique<WorldEntities::Mechanism>();
    logic=localLogic.get();
    }
  }

SignalReceiver::SignalReceiver(const Placement& p,bool camera)
  :SignalReceiver(p.world,p.logic,false,camera) {
  bind(p);
  }

void SignalReceiver::bind(const Placement& p) {
  neighbour=p.neighbour;
  addon=p.addon;
  const auto& b=p.bounds;
  bboxSize=Vec3(b.max.x-b.min.x,b.max.y-b.min.y,b.max.z-b.min.z)*0.5f;
  bboxOrigin=Vec3(b.max.x+b.min.x,b.max.y+b.min.y,b.max.z+b.min.z)*0.5f-p.position;
  box=owner.physic()->bboxObj(&callback,b);
  if(bboxSize!=Vec3()) {
    boxNpc=CollisionZone(owner,bboxOrigin+p.position,bboxSize);
    boxNpc.setCallback([this](Npc& npc){ onIntersect(npc); });
    }
  if(!logic->signal)
    logic->signal.emplace().name=p.name;
  vobName=logic->signal->name;
  target=logic->signal->target;
  owner.addTrigger(this);
  }

AbstractTrigger::AbstractTrigger(const WorldEntities::SceneEntry* parent, World& world, const WorldEntities::SceneEntry& data, Flags flags)
  :PlacedObject(parent,world,data,flags & ~Flags::Static),
   SignalReceiver(world,world.mechanism(data),data.role==WorldEntities::Role::Platform,false) {
  if(!logic->signal && data.placement.path.empty() && data.action) {
    auto& signal=logic->signal.emplace();
    signal.name=data.name;
    signal.target=data.action->target;
    }
  if(!logic->signal)
    throw std::runtime_error("Missing signal: "+data.placement.path);
  bind({world,logic,data.bounds,position(),data.name,fromNeighbour(),fromAddon()});
  script=data.role==WorldEntities::Role::Script;
  }

void AbstractTrigger::moveEvent() {
  move(transform());
  }

void AbstractTrigger::save(Serialize& fout) const {
  PlacedObject::save(fout);
  SignalReceiver::save(fout);
  }

void AbstractTrigger::load(Serialize& fin) {
  PlacedObject::load(fin);
  SignalReceiver::load(fin);
  }

std::string_view SignalReceiver::name() const {
  return vobName;
  }

bool SignalReceiver::isEnabled() const {
  return !logic->receiver.disabled;
  }

void SignalReceiver::processDelayedEvents() {
  auto& receiver=logic->receiver;
  if(script && (neighbour!=owner.inNeighbour() || addon!=owner.inAddon())) return;
  if(!receiver.pending || owner.tickCount()<receiver.delayedEvent.timeBarrier) return;
  auto evt=std::move(receiver.delayedEvent);
  receiver.delayedEvent={};
  receiver.pending=false;
  implProcessEvent(evt);
  }

void SignalReceiver::processEvent(const TriggerEvent& evt) {
  auto& receiver=logic->receiver;
  if(receiver.schedule(*logic->signal,evt,owner.tickCount())) {
    if(!script || (neighbour==owner.inNeighbour() && addon==owner.inAddon())) return implProcessEvent(evt);
    receiver.delayedEvent=evt;
    receiver.pending=true;
    }
  if(receiver.pending) owner.enableDefTrigger(*this);
  }

void SignalReceiver::implProcessEvent(const TriggerEvent& evt) {
  if(!logic->receiver.accept(*logic->signal,evt.type,owner.tickCount())) return;
  switch(evt.type) {
    case TriggerEvent::T_Untrigger: onUntrigger(evt); break;
    case TriggerEvent::T_Move: onGotoMsg(evt); break;
    default: onTrigger(evt); break;
    }
  }

void SignalReceiver::onTrigger(const TriggerEvent&) {
  Log::d("TODO: trigger[",name(),"]");
  }

void SignalReceiver::onUntrigger(const TriggerEvent&) {
  }

void SignalReceiver::onGotoMsg(const TriggerEvent&) {
  }

void SignalReceiver::move(const Matrix4x4& transform) {
  boxNpc.setPosition(Vec3(transform[3][0],transform[3][1],transform[3][2])+bboxOrigin);
  }

bool SignalReceiver::hasTicksEnabled() const {
  return logic->receiver.ticksEnabled;
  }

void SignalReceiver::onIntersect(Npc& n) {
  if(n.inTransit() || (script && (neighbour!=owner.inNeighbour() || addon!=owner.inAddon())))
    return;
  if(ignoreActors)
    return;
  if((n.isPlayer() ? !logic->signal->player : !logic->signal->npc) || !logic->signal->touch)
    return;
  if(!isEnabled())
    return;
  if(boxNpc.intersections().size()>0) {
    // enableTicks();
    TriggerEvent e(target,vobName,TriggerEvent::T_Touch);
    processEvent(e);
    }
  }

void SignalReceiver::tick(uint64_t) {
  }

void SignalReceiver::save(Serialize& fout) const {
  boxNpc.save(fout);
  }

void SignalReceiver::load(Serialize& fin) {
  boxNpc.load(fin);
  const auto& r=logic->receiver;
  if(r.pending) owner.enableDefTrigger(*this);
  if(r.ticksEnabled) owner.enableTicks(*this);
  }

bool SignalReceiver::hasDelayedEvents() const {
  return logic->receiver.pending;
  }

void SignalReceiver::enableTicks() {
  if(logic->receiver.ticksEnabled)
    return;
  logic->receiver.ticksEnabled = true;
  owner.enableTicks(*this);
  }

void SignalReceiver::disableTicks() {
  if(!logic->receiver.ticksEnabled)
    return;
  logic->receiver.ticksEnabled = false;
  owner.disableTicks(*this);
  }

const std::vector<Npc*>& SignalReceiver::intersections() const {
  return boxNpc.intersections();
  }

void SignalReceiver::Cb::onCollide(DynamicWorld::BulletBody& b) {
  if(!tg->logic->signal->object || !tg->logic->signal->touch)
    return;
  if(b.isSpell())
    return;
  TriggerEvent ex(tg->target,tg->vobName,tg->owner.tickCount(),TriggerEvent::T_Touch);
  tg->processEvent(ex);
  }
