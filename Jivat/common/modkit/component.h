#pragma once

#include "entityid.h"
#include "itemprops.h"

#include <set>
#include <string_view>

namespace modkit {

using ComponentFields = std::map<std::string,ItemPropValue,std::less<>>;

// Shared by all instances. Scalar defaults define field types. Only state is writable.
struct ComponentType {
  std::string id, owner;
  uint32_t version=0;
  ComponentFields config, state;
  std::set<std::string,std::less<>> events;
  std::map<std::string,ComponentFields> placements;
  bool openDoor=false, schedule=false;
  bool operator==(const ComponentType&) const = default;
  };

struct ComponentUpdate {
  struct Timer {
    std::string event, value;
    uint32_t delay=0;
    };
  ComponentFields fields;
  std::vector<Timer> timers;
  bool openDoor=false;
  };

struct ComponentCall {
  const ComponentType& type;
  EntityId entity;
  const ComponentFields& config;
  const ComponentFields& state;
  std::string_view event, value, emitter;
  bool reverse;
  uint64_t time;
  };

}
