#pragma once

#include "asset/worldtypes.h"
#include "worldentities.h"

namespace WorldEntities {
// The registration order is independent of the catalogue's spatial order.
// Transform parents are earlier rows in this array, never session IDs.
enum class Role : uint8_t {
  Anchor, Model, Scenery, Pickup, Point, Music, Light, Sound, Effect, Emitter, Camera, Damage, Quake,
  Target, Use, Hearth, Switch, Door, Bed, Container, Ladder,
  Control, Filter, Sequence, StartEvent, Relay, Batch, Script, Level, Platform
  };

struct UseDetails {
  std::string focus, owner, guild, item, condition, onState, contents, socket, group;
  int32_t states=0;
  bool overrideFocus=false;
  };

struct SignalTarget { std::string name; float delay=0; };

struct Action {
  std::string target, failure, function;
  std::vector<std::string> inputs;
  std::vector<SignalTarget> targets;
  asset::TriggerBatchMode mode {};
  asset::MessageFilterAction activate {}, deactivate {};
  bool ordered=false, failFirst=false, cancel=false, once=false;
  std::string openStart, openEnd, closeStart, closeEnd, moving;
  };

struct SceneEntry {
  virtual ~SceneEntry()=default;
  Key placement;
  Role role=Role::Model;
  std::string name;
  uint32_t parent=NoParent;
  uint32_t handle=UINT32_MAX; // transient, assigned on installation
  asset::Aabb bounds=asset::Aabb::zero();
  asset::Vec3 position {};
  asset::Mat3 rotation=asset::Mat3::identity();
  std::shared_ptr<asset::Visual> visual;
  bool visible=false, solid=true, fixed=true;
  asset::SpriteAlignment facing {};
  asset::AnimationType wind {};
  int32_t bias=0;
  float strength=0;
  std::shared_ptr<UseDetails> use;
  std::shared_ptr<Action> action;
  std::shared_ptr<asset::LightPreset> lamp;
  bool interactive() const { return role>=Role::Target && role<=Role::Ladder; }
  };
}
