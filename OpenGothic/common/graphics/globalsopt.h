#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string_view>

#include "settings.h"

// Stage 6.4c: Update globals batching & fine-grained sub-marker telemetry (platform layer).
// Runtime switches:
//   - [INTERNAL] globalsBatch=0|1 (default 1), OPENGOTHIC_GLOBALS_BATCH=0|1 overrides INI.
//   - [INTERNAL] globalsProfileMarkers=0|1 (default 0), OPENGOTHIC_GLOBALS_PROFILE_MARKERS=0|1 overrides INI.
namespace GlobalsOpt {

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

inline std::optional<bool>& batchOverride() {
  static std::optional<bool> ov;
  return ov;
  }

inline void setBatchOverride(std::optional<bool> ov) {
  batchOverride() = ov;
  }

inline bool resolveBatch(bool iniEnabled, const char* envValue) {
  if(const auto& ov = batchOverride(); ov.has_value())
    return *ov;
  bool val = iniEnabled;
  if(envValue!=nullptr && *envValue!='\0')
    parseSwitch(envValue, val);
  return val;
  }

inline bool envOrIniBatch(bool& fromEnv) {
  bool iniVal = true;
  if(::Settings::exists()) {
    const auto ini = ::Settings::getS("INTERNAL", "globalsBatch");
    if(!ini.empty())
      parseSwitch(ini, iniVal);
    }
  const char* env = std::getenv("OPENGOTHIC_GLOBALS_BATCH");
  bool val = iniVal;
  if(env!=nullptr && *env!='\0' && parseSwitch(env, val)) {
    fromEnv = true;
    return val;
    }
  fromEnv = false;
  return iniVal;
  }

inline bool isBatchEnabled(bool settingsValue) {
  if(const auto& ov = batchOverride(); ov.has_value())
    return *ov;
  return settingsValue;
  }

inline bool isBatchEnabled() {
  if(const auto& ov = batchOverride(); ov.has_value())
    return *ov;
  bool dummy = false;
  return envOrIniBatch(dummy);
  }

inline std::optional<bool>& profileMarkersOverride() {
  static std::optional<bool> ov;
  return ov;
  }

inline void setProfileMarkersOverride(std::optional<bool> ov) {
  profileMarkersOverride() = ov;
  }

inline bool resolveProfileMarkers(bool iniEnabled, const char* envValue) {
  if(const auto& ov = profileMarkersOverride(); ov.has_value())
    return *ov;
  bool val = iniEnabled;
  if(envValue!=nullptr && *envValue!='\0')
    parseSwitch(envValue, val);
  return val;
  }

inline bool envOrIniProfileMarkers(bool& fromEnv) {
  bool iniVal = false;
  if(::Settings::exists()) {
    const auto ini = ::Settings::getS("INTERNAL", "globalsProfileMarkers");
    if(!ini.empty())
      parseSwitch(ini, iniVal);
    }
  const char* env = std::getenv("OPENGOTHIC_GLOBALS_PROFILE_MARKERS");
  bool val = iniVal;
  if(env!=nullptr && *env!='\0' && parseSwitch(env, val)) {
    fromEnv = true;
    return val;
    }
  fromEnv = false;
  return iniVal;
  }

inline bool isProfileMarkersEnabled() {
  if(const auto& ov = profileMarkersOverride(); ov.has_value())
    return *ov;
  bool dummy = false;
  return envOrIniProfileMarkers(dummy);
  }

inline bool isProfileMarkersEnabled(bool settingsValue) {
  if(const auto& ov = profileMarkersOverride(); ov.has_value())
    return *ov;
  return settingsValue;
  }

constexpr uint32_t uboVec4Count(size_t byteSize) {
  return uint32_t(byteSize / 16u);
  }

constexpr uint32_t uboCopyGroupsX(size_t byteSize) {
  return (uboVec4Count(byteSize) + 63u) / 64u;
  }

constexpr size_t alignedClearBytes(size_t elemCount, size_t elemSize) {
  return ((elemCount * elemSize) + 15u) & ~size_t(15u);
  }

constexpr uint32_t clearVec4Count(size_t alignedByteSize) {
  return uint32_t(alignedByteSize / 16u);
  }

} // namespace GlobalsOpt
