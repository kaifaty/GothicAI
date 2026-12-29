#pragma once

#include <cstdlib>
#include <string_view>

namespace WaterMaterial {

// Global Water V2 switch: JIVAT_WATER_V2=0|1 overrides [INTERNAL] waterV2 (default 1).
struct SwitchState final {
  bool setting  = true;
  int  override = -1; // -1: none, 0: forced off, 1: forced on
  };

inline SwitchState& switchState() {
  static SwitchState s;
  return s;
  }

inline void syncSetting(bool on) {
  switchState().setting = on;
  }

inline void setEnabled(bool on) {
  switchState().override = on ? 1 : 0;
  }

inline void clearOverride() {
  switchState().override = -1;
  }

inline bool enabled() {
  const auto& s = switchState();
  if(s.override>=0)
    return s.override!=0;
  if(const char* e = std::getenv("JIVAT_WATER_V2"))
    return std::string_view(e)!="0";
  return s.setting;
  }

}
