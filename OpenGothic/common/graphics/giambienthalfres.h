#pragma once

#include <cstdlib>
#include <optional>
#include <string_view>

#include "settings.h"

// Half-res GI probe gather + depth/normal joint bilateral upsample (Phase 6 Stage 6.2, platform layer).
// Runtime switch: [INTERNAL] giAmbientHalfRes=0|1 (default 1), OPENGOTHIC_GI_AMBIENT_HALF_RES=0|1 overrides INI.
namespace GiAmbientHalfRes {

inline bool parseSwitch(std::string_view s, bool& out) {
  if(s=="0" || s=="off" || s=="false" || s=="no") {
    out = false;
    return true;
    }
  if(s=="1" || s=="on" || s=="true" || s=="yes") {
    out = true;
    return true;
    }
  return false;
  }

inline std::optional<bool>& enabledOverride() {
  static std::optional<bool> ov;
  return ov;
  }

inline void setEnabledOverride(std::optional<bool> ov) {
  enabledOverride() = ov;
  }

inline bool resolve(bool iniEnabled, const char* envValue) {
  if(const auto& ov = enabledOverride(); ov.has_value())
    return *ov;
  bool val = iniEnabled;
  if(envValue!=nullptr && *envValue!='\0')
    parseSwitch(envValue, val);
  return val;
  }

inline bool envOrIniEnabled(bool& fromEnv) {
  bool iniVal = true;
  if(::Settings::exists()) {
    const auto ini = ::Settings::getS("INTERNAL", "giAmbientHalfRes");
    if(!ini.empty())
      parseSwitch(ini, iniVal);
    }
  const char* env = std::getenv("OPENGOTHIC_GI_AMBIENT_HALF_RES");
  bool val = iniVal;
  if(env!=nullptr && *env!='\0' && parseSwitch(env, val)) {
    fromEnv = true;
    return val;
    }
  fromEnv = false;
  return iniVal;
  }

inline bool isEnabled(bool settingsValue) {
  if(const auto& ov = enabledOverride(); ov.has_value())
    return *ov;
  return settingsValue;
  }

} // namespace GiAmbientHalfRes
