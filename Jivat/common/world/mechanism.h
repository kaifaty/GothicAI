#pragma once

#include "asset/worldtypes.h"
#include "worldentities.h"

#include <Tempest/Matrix4x4>
#include <optional>
#include <map>

class Serialize;

class TriggerEvent final {
  public:
    enum Type : uint8_t {
      T_Trigger,
      T_Untrigger,
      T_Enable,
      T_Disable,
      T_ToggleEnable,
      T_Touch,
      T_StartupFirstTime,
      T_Startup,
      T_Move,
      };

    TriggerEvent()=default;
    TriggerEvent(std::string target, std::string emitter, Type type):target(std::move(target)), emitter(std::move(emitter)), type(type){}
    TriggerEvent(std::string target, std::string emitter, uint64_t t, Type type)
      :target(std::move(target)), emitter(std::move(emitter)),type(type),timeBarrier(t){}

    std::string       target;
    std::string       emitter;
    Type              type        = T_Trigger;
    uint64_t          timeBarrier = 0;
    struct {
      asset::MoverMessageType msg = asset::MoverMessageType::FIXED_DIRECT;
      int32_t                  key = 0;
      } move;
  };

namespace WorldEntities {

// These records belong to the simulation. No render, device, body or NPC
// pointer is part of their lifetime or their serialized representation.
struct UseState {
  int32_t state=-1;
  bool reverseState=false, loopState=false, locked=false, isLockCracked=false;
  uint64_t started=0, waitAnim=0, offset=0;
  bool pending=false, untrigger=false;

  void transition(uint64_t now,uint64_t duration,bool reverse);
  float phase(uint64_t now) const;
  bool crossed(uint64_t now);
  };

struct SignalState {
  uint32_t emitCount=0, next=0, count=0;
  std::vector<bool> keys;
  bool disabled=false, ticksEnabled=false;
  uint64_t emitTimeLast=0, repeatTimeout=0;
  TriggerEvent delayedEvent;
  bool pending=false;
  bool schedule(const Signal& spec,const TriggerEvent& event,uint64_t now);
  bool accept(const Signal& spec,TriggerEvent::Type type,uint64_t now);
  };

struct Track : Motion {
  std::vector<uint64_t> durations;
  Tempest::Matrix4x4 origin=Tempest::Matrix4x4::mkIdentity();
  void prepare(float rotationsPerSecond);
  };

struct MotionState {
  enum State : uint8_t { Idle, Loop, Open, OpenTimed, Close, SingleKey };
  State state=Idle;
  uint64_t frameTime=0;
  uint32_t frame=0, targetFrame=UINT32_MAX;

  bool command(const Track& path,const TriggerEvent& event);
  // True only when a destination was crossed, never while sampling a pose.
  bool advance(const Track& path,uint64_t dt,bool occupied);
  void place(Track& path,const Tempest::Matrix4x4& local) const;
  Tempest::Matrix4x4 localTransform(const Track& path) const;
  private:
    Tempest::Matrix4x4 sample(const Track& path) const;
    uint32_t segment() const;
    float progress(const Track& path,uint32_t from,uint32_t to) const;
  };

struct Mechanism {
  std::optional<Interaction> interaction;
  std::optional<Signal> signal;
  std::optional<Track> motion;
  UseState use;
  SignalState receiver;
  MotionState movement;
  };

using Mechanisms=std::map<Key,Mechanism>;
Mechanisms readMechanisms(const Catalogue& catalogue, const WorldCellManifest& manifest);
void saveMechanisms(Serialize& out,const Mechanisms& records);
void loadMechanisms(Serialize& in,Mechanisms& records);

}
