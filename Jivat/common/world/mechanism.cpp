#include "mechanism.h"

#include "graphics/mesh/animmath.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

using namespace Tempest;

namespace WorldEntities {

void UseState::transition(uint64_t now,uint64_t duration,bool reverse) {
  started=now;
  offset=0;
  waitAnim=now+duration;
  untrigger=reverse;
  pending=true;
  }

float UseState::phase(uint64_t now) const {
  if(!pending) return state>0 ? 1.f : 0.f;
  const float fraction=now>=waitAnim ? 1.f : float(offset+std::max(now,started)-started)/float(offset+waitAnim-started);
  return untrigger ? 1.f-fraction : fraction;
  }

bool UseState::crossed(uint64_t now) {
  if(!pending || now<waitAnim) return false;
  pending=false;
  return true;
  }

bool SignalState::schedule(const Signal& spec,const TriggerEvent& event,uint64_t now) {
  if(pending || (emitTimeLast && now-emitTimeLast<uint64_t(spec.cooldown*1000.f))) return false;
  if(spec.delay<=0) return true;
  delayedEvent=event;
  delayedEvent.timeBarrier=now+uint64_t(spec.delay*1000.f);
  pending=true;
  return false;
  }

bool SignalState::accept(const Signal& spec,TriggerEvent::Type type,uint64_t now) {
  emitTimeLast=now;
  switch(type) {
    case TriggerEvent::T_Enable:       disabled=false; return false;
    case TriggerEvent::T_Disable:      disabled=true; return false;
    case TriggerEvent::T_ToggleEnable: disabled=!disabled; return false;
    case TriggerEvent::T_Untrigger:    return !disabled && spec.untrigger;
    case TriggerEvent::T_Move:         return !disabled;
    default: break;
    }
  if(disabled || emitCount>=spec.limit ||
     (type==TriggerEvent::T_Touch && !spec.touch) ||
     (type==TriggerEvent::T_Trigger && !spec.activate)) return false;
  ++emitCount;
  return true;
  }

void Track::prepare(float rotationsPerSecond) {
  durations.clear();
  if(speed<=0 || frames.size()<2) return;
  const float rotations=rotationsPerSecond;
  for(size_t i=0;i<frames.size();++i) {
    const auto& a=frames[i];
    const auto& b=frames[(i+1)%frames.size()];
    const float length=Vec3(b.position.x-a.position.x,b.position.y-a.position.y,b.position.z-a.position.z).length();
    const auto& p=a.rotation;
    const auto& q=b.rotation;
    const float dot=p.x*q.x+p.y*q.y+p.z*q.z+p.w*q.w;
    const float angle=std::acos(std::clamp(2.f*dot*dot-1.f,-1.f,1.f));
    // Below 0.01 cm the original mover speed is in rotations per second.
    const float ms=length>0.01f ? length/speed : angle*1000.f/(2.f*float(M_PI)*rotations);
    if(!(ms<1.e15f)) throw std::invalid_argument("invalid mover duration");
    durations.push_back(std::max<uint64_t>(1,uint64_t(ms)));
    }
  }

uint32_t MotionState::segment() const {
  return state==Close && frame>0 ? frame-1 : frame;
  }

bool MotionState::command(const Track& path,const TriggerEvent& event) {
  if(path.durations.empty()) return false;
  using Mode=asset::MoverBehavior;
  const auto mode=Mode(path.behavior);
  const auto last=uint32_t(path.frames.size()-1);
  uint32_t goal=last;
  if(event.type==TriggerEvent::T_Move) {
    if(mode!=Mode::SINGLE_KEYS || state!=Idle) return false;
    switch(event.move.msg) {
      case asset::MoverMessageType::NEXT: goal=std::min(last,frame+1); break;
      case asset::MoverMessageType::PREVIOUS: goal=frame>0 ? frame-1 : 0; break;
      default: goal=uint32_t(event.move.key); break;
      }
    if(goal>last) return false;
    }
  else if(event.type==TriggerEvent::T_Untrigger) {
    if(mode!=Mode::TRIGGER_CONTROL) return false;
    goal=0;
    }
  else if(mode==Mode::SINGLE_KEYS) return false;
  else if(mode==Mode::LOOP) {
    if(state==Loop) return false;
    state=Loop;
    targetFrame=UINT32_MAX;
    return true;
    }
  else if(mode==Mode::TOGGLE && (state==Open || (state==Idle && frame!=0))) goal=0;
  else if(state==OpenTimed) {
    frameTime=0;
    return false;
    }
  if(state==Idle && frame==goal) return false;
  if(state!=Idle && targetFrame==goal) return false;

  // Mirror the time in the *current* segment before changing the endpoint.
  const bool backwards=goal<frame || (frame==goal && state==Open);
  if((state==Open && backwards) || (state==Close && !backwards)) {
    frameTime=path.durations.at(segment())-frameTime;
    frame=state==Open ? frame+1 : frame-1;
    }
  targetFrame=goal;
  state=backwards ? Close : mode==Mode::SINGLE_KEYS ? SingleKey : Open;
  return true;
  }

bool MotionState::advance(const Track& path,uint64_t dt,bool occupied) {
  if(state==Idle || path.durations.empty()) return false;
  if(state==OpenTimed) {
    const auto hold=uint64_t(path.hold*1000.f);
    const auto left=hold-std::min(hold,frameTime);
    if(dt<left) { frameTime+=dt; return false; }
    dt-=left;
    frameTime=0;
    state=Close;
    targetFrame=0;
    }
  if(state==Close && occupied) return false;
  if(state==Loop && dt>=path.durations[frame]) {
    uint64_t cycle=0;
    for(auto time:path.durations) cycle+=time;
    if(cycle!=0) dt%=cycle;
    }
  while(frame!=targetFrame) {
    const auto length=path.durations.at(segment());
    const auto left=length-std::min(length,frameTime);
    if(dt<left) { frameTime+=dt; return false; }
    dt-=left;
    frameTime=0;
    frame=state==Close ? frame-1 : uint32_t((frame+1)%path.frames.size());
    }
  state=state==Open && path.behavior==uint8_t(asset::MoverBehavior::OPEN_TIME) ? OpenTimed : Idle;
  frameTime=0;
  return true;
  }

float MotionState::progress(const Track& path,uint32_t f1,uint32_t f2) const {
  float a=state==Idle || state==OpenTimed ? 0 : float(frameTime)/float(path.durations[f1]);
  if(state==Close) a=1.f-a;
  bool start = (f1==0 && state!=Loop);
  bool end   = (f2==path.frames.size()-1 && state!=Loop);
  switch(asset::MoverSpeedType(path.easing)) {
    case asset::MoverSpeedType::CONSTANT:
      break;
    case asset::MoverSpeedType::SLOW_START_END:
    case asset::MoverSpeedType::SEGMENT_SLOW_START_END:
      if((start && end) || asset::MoverSpeedType(path.easing)==asset::MoverSpeedType::SEGMENT_SLOW_START_END)
        a = (3 - 2*a) * a*a;
      else if(start)
        a = (2 - a) * a*a;
      else if(end)
        a = ((1 - a)*a + 1)*a;
      break;
    case asset::MoverSpeedType::SLOW_START:
    case asset::MoverSpeedType::SEGMENT_SLOW_START:
      if(start || asset::MoverSpeedType(path.easing)==asset::MoverSpeedType::SEGMENT_SLOW_START)
        a = (2 - a) * a*a;
      break;
    case asset::MoverSpeedType::SLOW_END:
    case asset::MoverSpeedType::SEGMENT_SLOW_END:
      if(end || asset::MoverSpeedType(path.easing)==asset::MoverSpeedType::SEGMENT_SLOW_END)
        a = ((1 - a)*a + 1)*a;
      break;
    }
  return std::clamp(a,0.f,1.f);
  }

void MotionState::place(Track& path,const Matrix4x4& local) const {
  path.origin=local;
  if(path.frames.empty()) return;
  const auto& first=path.frames.front();
  auto base=state==Idle && frame==0 ? mkMatrix({first.position,first.rotation}) : sample(path);
  base.inverse();
  path.origin.mul(base);
  }

Matrix4x4 MotionState::localTransform(const Track& path) const {
  auto result=path.origin;
  result.mul(sample(path));
  return result;
  }

Matrix4x4 MotionState::sample(const Track& path) const {
  if(path.frames.empty()) return Matrix4x4::mkIdentity();
  const auto last=uint32_t(path.frames.size()-1);
  if(last==0 || path.durations.empty()) return mkMatrix({path.frames.at(frame).position,path.frames.at(frame).rotation});
  const uint32_t f1=state==Loop ? frame : std::min(segment(),last-1);
  const uint32_t f2=f1==last ? 0 : f1+1;
  const float a=frame==last && state!=Loop && state!=Close ? 1.f : progress(path,f1,f2);
  asset::AnimationSample fr      = {};
  Vec3                    forward = {};
  if(asset::MoverLerpType(path.curve)==asset::MoverLerpType::LINEAR) {
    auto& pos1 = path.frames[f1].position;
    auto& pos2 = path.frames[f2].position;
    forward = {pos2.x-pos1.x,pos2.y-pos1.y,pos2.z-pos1.z};
    if(path.orient) {
      fr.position.x = pos1.x + forward.x*a;
      fr.position.y = pos1.y + forward.y*a;
      fr.position.z = pos1.z + forward.z*a;
      } else {
      fr = mix({path.frames[f1].position,path.frames[f1].rotation},
               {path.frames[f2].position,path.frames[f2].rotation},a);
      }
    } else {
    auto& kF0 = path.frames[f1==0 ? (state==Loop ? last : 0) : f1-1].position;
    auto& kF1 = path.frames[f1].position;
    auto& kF2 = path.frames[f2].position;
    auto& kF3 = path.frames[f2==last ? (state==Loop ? 0 : last) : f2+1].position;
    Vec3  p0  = {kF0.x,kF0.y,kF0.z};
    Vec3  p1  = {kF1.x,kF1.y,kF1.z};
    Vec3  p2  = {kF2.x,kF2.y,kF2.z};
    Vec3  p3  = {kF3.x,kF3.y,kF3.z};
    Vec3  b1  =  -p0 +   p1 - p2 + p3;
    Vec3  b2  = 2*p0 - 2*p1 + p2 - p3;
    Vec3  b3  =  -p0        + p2;
    Vec3  pos = ((b1*a + b2)*a + b3)*a + p1;
    forward       = (3*b1*a + 2*b2)*a + b3;
    fr.position.x = pos.x;
    fr.position.y = pos.y;
    fr.position.z = pos.z;
    if(!path.orient)
      fr.rotation = slerp(path.frames[f1].rotation,path.frames[f2].rotation,a);
    }

  if(!path.orient)
    return mkMatrix(fr);
  if(forward.quadLength()<1.e-10f) {
    fr.rotation=slerp(path.frames[f1].rotation,path.frames[f2].rotation,a);
    return mkMatrix(fr);
    }
  Vec3 z  = Vec3::normalize(forward);
  Vec3 up = std::abs(z.y)<0.999f ? Vec3(0,1,0) : Vec3(1,0,0);
  Vec3 x  = Vec3::normalize(Vec3::crossProduct(up,z));
  Vec3 y  = Vec3::crossProduct(z,x);
  return {
         x.x, y.x, z.x, fr.position.x,
         x.y, y.y, z.y, fr.position.y,
         x.z, y.z, z.z, fr.position.z,
         0,   0,   0,   1
         };
  }

Mechanisms readMechanisms(const Catalogue& catalogue, const WorldCellManifest& manifest) {
  Mechanisms result;
  for(const auto& block:catalogue.blocks()) {
    if(block.kind!=Kind::Interaction && block.kind!=Kind::Signal && block.kind!=Kind::Motion) continue;
    for(auto& row:catalogue.read(block.kind,block.cell)) {
      auto& m=result[catalogue.identities()[row.entity].key];
      if(auto* spec=std::get_if<Interaction>(&row.value)) {
        m.interaction=std::move(*spec);
        m.use.locked=m.interaction->locked;
        m.use.isLockCracked=!m.use.locked;
        }
      else if(auto* signal=std::get_if<Signal>(&row.value)) {
        m.signal=std::move(*signal);
        m.receiver.disabled=!m.signal->enabled;
        }
      else m.motion=Track{std::get<Motion>(std::move(row.value)),{}};
      }
    }
  for(auto& [key,m]:result) {
    if(bool(m.interaction)==bool(m.signal) || bool(m.motion)!=(m.signal && m.signal->type==Signal::Mover))
      throw std::runtime_error(key.path+": invalid mechanism components");
    if(m.motion) {
      const auto rate=manifest.rotationsPerSecond.find(key.path);
      const auto speed=m.motion->speed;
      m.motion->prepare(rate!=manifest.rotationsPerSecond.end() ? rate->second : speed*(speed<0.006f ? 300.f : 1.f));
      }
    }
  return result;
  }

}
