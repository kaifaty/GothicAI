#pragma once

#include "game/rpgvocabulary.h"
#include "modkit/entityid.h"
#include "world/npcsimtick.h"

#include <Tempest/Vec>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace WorldEntities {

// One actor survives changes of solver, view and tick frequency. The cadence
// carries elapsed world time across a handoff, even during a camera cut.
struct ActorSimulation {
  modkit::EntityId id;
  NpcSimTick::State clock;
  NpcSimTier tier=NpcSimTier::Full;
  bool assigned=false;
  std::optional<NpcSimTier> overrideTier;

  static bool needsBody(NpcSimTier next,bool inTransit) {
    return !inTransit && next==NpcSimTier::Full;
    }
  };

// A pose may be requested by a camera or a combat query while the physical
// actor is absent. Only the first consumer pays the accumulated animation time.
struct ActorAnimation {
  uint64_t pending=0;
  bool societyDebt=false;

  bool defer(uint64_t dt) {
    const bool first=pending==0 && dt!=0;
    pending+=dt;
    return first;
    }
  uint64_t consume() { return std::exchange(pending,0); }
  };

// Sparse, one per world. The owner is stable across a new process and is
// independent of the hero's position in the active NPC array.
struct ActorTransfer {
  enum Phase : uint8_t { Idle, Preparing, Travelling, Returning };
  Phase phase=Idle;
  modkit::EntityId actor;
  uint64_t id=0;
  Tempest::Vec3 source={},destination={};
  float yaw=0,sourceYaw=0;
  int32_t mana=0;
  std::string scroll;
  bool spell=false;

  void begin(modkit::EntityId who,uint64_t& next) {
    if(!who || phase!=Idle || !next || next==UINT64_MAX)
      throw std::logic_error("invalid teleport request");
    actor=who;
    id=next++;
    }
  bool travelling() const { return phase==Travelling || phase==Returning; }
  Tempest::Vec3 goal() const { return phase==Returning ? source : destination; }
  bool owns(modkit::EntityId who) const { return actor && actor==who; }
  };
}
