#include "movetrigger.h"
#include "resources.h"

#include <Tempest/Log>

#include "game/serialize.h"
#include "game/physicssave.h"
#include "world/world.h"

using namespace Tempest;
using WorldEntities::MotionState;

MoveTrigger::MoveTrigger(const WorldEntities::SceneEntry* parent, World& world, const WorldEntities::SceneEntry& mover, Flags flags)
  :AbstractTrigger(parent,world,mover,flags) {
  if(!logic->motion)
    throw std::runtime_error("Missing platform path: "+mover.placement.path);
  sfxOpenStart    = mover.action->openStart;
  sfxOpenEnd      = mover.action->openEnd;
  sfxCloseStart   = mover.action->closeStart;
  sfxCloseEnd     = mover.action->closeEnd;
  sfxMoving       = mover.action->moving;
  if(mover.visual) visualName=mover.visual->name;

  if(!visualName.empty() && (mover.solid || mover.fixed)) {
    if(auto mesh = Resources::loadMesh(mover.visual->name))
      physic = PhysicMesh(*mesh,*world.physic(),true,transform());
    if(!mover.placement.path.empty())
      physic.bindPlatform(mover.placement.path,transform());
    }

  logic->movement.place(*logic->motion,localTransform());
  invalidateView();
  MoveTrigger::moveEvent();
  }

void MoveTrigger::load(Serialize& fin) {
  AbstractTrigger::load(fin);
  // Child static objects have no save record. Recompose them now, including
  // rotation, even if the mover is already at rest when opening the slot.
  if(logic->movement.state!=MotionState::Idle || logic->movement.frame!=0)
    setLocalTransform(logic->movement.localTransform(*logic->motion));
  else setLocalTransform(localTransform());
  invalidateView();
  if(logic->movement.state!=MotionState::Idle) enableTicks();
  }

void MoveTrigger::emitSound(std::string_view snd,bool freeSlot) const {
  if(snd.empty())
    return;
  auto p   = position();
  auto sfx = ::Sound(world,::Sound::T_Regular,snd,p,0,freeSlot);
  sfx.play();
  }

void MoveTrigger::updateView() {
  const auto* residency=world.chunkResidency();
  if(!residency || !world.view() || !residency->viewKnown()) return;
  const auto pos=position();
  using State=ChunkResidency::State;
  const auto next=residency->cameraDesired(ChunkId::fromPosition(pos.x,pos.z),visible ? State::Far : State::Outside);
  if(visible==(next!=State::Outside)) return;
  visible=next!=State::Outside;
  invalidateView();
  }

void MoveTrigger::invalidateView() {
  if(world.staticObjects() && !visible) {
    view={};
    return;
    }
  if(visualName.empty() || (isDynamic() && !view.isEmpty())) return;
  if(logic->movement.state!=MotionState::Idle || isDynamic())
    view=world.addView(visualName);
  else view=world.addStaticView(visualName);
  view.setObjMatrix(transform());
  }

void MoveTrigger::moveEvent() {
  AbstractTrigger::moveEvent();
  physic.setObjMatrix(transform());
  view.setObjMatrix(transform());
  }

void MoveTrigger::onTrigger(const TriggerEvent& e)   { command(e); }
void MoveTrigger::onUntrigger(const TriggerEvent& e) { command(e); }
void MoveTrigger::onGotoMsg(const TriggerEvent& e)   { command(e); }

void MoveTrigger::command(const TriggerEvent& event) {
  auto& p=logic->movement;
  if(!p.command(*logic->motion,event)) return;
  if(p.state==MotionState::Open) emitSound(sfxOpenStart);
  if(p.state==MotionState::Close) emitSound(sfxCloseStart);
  invalidateView();
  enableTicks();
  }

void MoveTrigger::tick(uint64_t dt) {
  auto& p=logic->movement;
  const auto& path=*logic->motion;
  const auto before=p.state;
  if(before==MotionState::Idle) { disableTicks(); return; }
  // A platform carrying a passenger must still move. Only an automatically
  // closing passage waits for the sensor to clear.
  const bool occupied=world.staticObjects() && path.behavior==uint8_t(asset::MoverBehavior::OPEN_TIME) &&
                      !intersections().empty();
  const bool reached=p.advance(path,dt,occupied);
  if(before==MotionState::OpenTimed && p.state==MotionState::OpenTimed) return;
  if(p.state==MotionState::Close && occupied) return;
  setLocalTransform(p.localTransform(path));
  if(!reached) {
    emitSound(sfxMoving);
    return;
    }
  if(!target.empty()) world.triggerEvent(TriggerEvent(target,vobName,TriggerEvent::T_Trigger));
  if(before==MotionState::Open) emitSound(sfxOpenEnd);
  if(before==MotionState::Close || before==MotionState::OpenTimed) emitSound(sfxCloseEnd);
  if(p.state==MotionState::Idle) {
    invalidateView();
    disableTicks();
    }
  }
