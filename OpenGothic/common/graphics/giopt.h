#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string_view>

#include "settings.h"

// RT-GI Stage 6.3 optimizations (platform layer):
// - 2x2 jittered GI-Alloc ([INTERNAL] giAllocStride=1|2, OPENGOTHIC_GI_ALLOC_STRIDE=1|2)
// - Active-probe indirect GI-Lighting ([INTERNAL] giActiveDispatch=0|1, OPENGOTHIC_GI_ACTIVE_DISPATCH=0|1)
// - Stabilized relitPeriod floor ([INTERNAL] giStableRelit=0|1, OPENGOTHIC_GI_STABLE_RELIT=0|1)
namespace GiOpt {

struct Size2 {
  uint32_t w = 0;
  uint32_t h = 0;
  };

struct Jitter2 {
  uint32_t x = 0;
  uint32_t y = 0;
  };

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

inline bool parseStride(std::string_view s, uint32_t& out) {
  if(s=="1") {
    out = 1u;
    return true;
    }
  if(s=="2") {
    out = 2u;
    return true;
    }
  return false;
  }

inline std::optional<uint32_t>& allocStrideOverride() {
  static std::optional<uint32_t> ov;
  return ov;
  }

inline std::optional<bool>& activeDispatchOverride() {
  static std::optional<bool> ov;
  return ov;
  }

inline std::optional<bool>& stableRelitOverride() {
  static std::optional<bool> ov;
  return ov;
  }

inline void setAllocStrideOverride(std::optional<uint32_t> ov) {
  allocStrideOverride() = ov;
  }

inline void setActiveDispatchOverride(std::optional<bool> ov) {
  activeDispatchOverride() = ov;
  }

inline void setStableRelitOverride(std::optional<bool> ov) {
  stableRelitOverride() = ov;
  }

inline uint32_t envOrIniAllocStride(bool& fromEnv) {
  uint32_t iniVal = 2u;
  if(::Settings::exists()) {
    const auto ini = ::Settings::getS("INTERNAL", "giAllocStride");
    if(!ini.empty())
      parseStride(ini, iniVal);
    }
  const char* env = std::getenv("OPENGOTHIC_GI_ALLOC_STRIDE");
  uint32_t val = iniVal;
  if(env!=nullptr && *env!='\0' && parseStride(env, val)) {
    fromEnv = true;
    return val;
    }
  fromEnv = false;
  return iniVal;
  }

inline bool envOrIniActiveDispatch(bool& fromEnv) {
  bool iniVal = true;
  if(::Settings::exists()) {
    const auto ini = ::Settings::getS("INTERNAL", "giActiveDispatch");
    if(!ini.empty())
      parseSwitch(ini, iniVal);
    }
  const char* env = std::getenv("OPENGOTHIC_GI_ACTIVE_DISPATCH");
  bool val = iniVal;
  if(env!=nullptr && *env!='\0' && parseSwitch(env, val)) {
    fromEnv = true;
    return val;
    }
  fromEnv = false;
  return iniVal;
  }

inline bool envOrIniStableRelit(bool& fromEnv) {
  bool iniVal = true;
  if(::Settings::exists()) {
    const auto ini = ::Settings::getS("INTERNAL", "giStableRelit");
    if(!ini.empty())
      parseSwitch(ini, iniVal);
    }
  const char* env = std::getenv("OPENGOTHIC_GI_STABLE_RELIT");
  bool val = iniVal;
  if(env!=nullptr && *env!='\0' && parseSwitch(env, val)) {
    fromEnv = true;
    return val;
    }
  fromEnv = false;
  return iniVal;
  }

inline uint32_t effectiveAllocStride(uint32_t settingsValue) {
  const uint32_t raw = allocStrideOverride().value_or(settingsValue);
  return raw<=1u ? 1u : 2u;
  }

inline bool isActiveDispatchEnabled(bool settingsValue) {
  return activeDispatchOverride().value_or(settingsValue);
  }

inline bool isStableRelitEnabled(bool settingsValue) {
  return stableRelitOverride().value_or(settingsValue);
  }

inline Size2 allocDispatchSize(uint32_t w, uint32_t h, uint32_t stride) {
  const uint32_t s = (stride==2u ? 2u : 1u);
  return { (w + s - 1u)/s, (h + s - 1u)/s };
  }

inline Jitter2 allocJitter(uint32_t frameId, uint32_t stride) {
  if(stride==2u)
    return { frameId & 1u, (frameId >> 1u) & 1u };
  return { 0u, 0u };
  }

inline uint32_t computeRelitPeriod(float frameTime, bool stableRelit, float giRefresh = 0.125f) {
  const float ft = frameTime>0.f ? frameTime : (1.f/60.f);
  uint32_t period = stableRelit ? 8u : 4u;
  while(period<32u && float(period*2u)*ft<=giRefresh*1.5f)
    period *= 2u;
  return period;
  }

inline float computeBlendAlpha(float dt, float giTau = 0.1f) {
  return dt>0.f ? (1.f - std::exp(-dt/giTau)) : 0.f;
  }

inline uint32_t relightWorkgroups(uint32_t relightCount, uint32_t relitPeriod) {
  if(relightCount==0u)
    return 0u;
  const uint64_t perProbe = 256u/std::max(relitPeriod, 1u);
  const uint64_t groups   = (uint64_t(relightCount)*perProbe + 63u)/64u;
  return uint32_t(std::min<uint64_t>(groups, 65535u));
  }

} // namespace GiOpt
