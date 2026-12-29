#pragma once

#include "packagestate.h"

namespace modkit {

// Both hosts stage these commands in the same order as the script.
struct PackageCommand {
  struct SetState {
    std::string key;
    ItemPropValue value;
    std::string scope{};
    };
  struct SetTime {
    int32_t hour;
    int32_t minute;
    };
  std::variant<SetState, SetTime> action;

  bool validate(std::string& error) const {
    if(auto t = std::get_if<SetTime>(&action)) {
      if(t->hour<0 || t->hour>23 || t->minute<0 || t->minute>59) {
        error = "set_time: hour must be 0..23 and minute 0..59";
        return false;
        }
      }
    return true;
    }

  template<class Clock>
  bool apply(Clock& clock, PackageState& state, const std::string& owner, std::string& error) const {
    if(auto t = std::get_if<SetTime>(&action)) {
      if(!clock.setTime(t->hour, t->minute)) {
        error = "commit failed during set_time";
        return false;
        }
      }
    else {
      auto& entry = std::get<SetState>(action);
      if(entry.scope.empty())
        state.set(owner, entry.key, entry.value);
      else
        state.setScoped(owner, entry.scope, entry.key, entry.value);
      }
    return true;
    }
  };

} // namespace modkit
