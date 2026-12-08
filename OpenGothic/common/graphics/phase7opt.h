#pragma once

#include <Tempest/Log>

#include <cstdlib>
#include <optional>
#include <string_view>

#include "settings.h"

// Phase 7.1 GPU render optimization flags (docs/render-opt-phase7-plan.md):
//   - OPENGOTHIC_GRASS_OPT             / [INTERNAL] grassOpt              (default 1): Grass VS motion/quadrature fast-paths
//   - OPENGOTHIC_VSM_SUN_EARLY_OUT     / [INTERNAL] vsmSunEarlyOut        (default 1): VSM Sun same-page + 5-tap penumbra early-out
//   - OPENGOTHIC_MOTION_BLUR_ADAPTIVE  / [INTERNAL] motionBlurAdaptive    (default 1): MotionBlur-gather adaptive tapPairs
namespace Phase7Opt {

namespace detail {

inline bool parseBool(const char* value, bool& out) {
  if(value == nullptr || *value == '\0')
    return false;
  const std::string_view v(value);
  if(v == "1" || v == "true" || v == "on" || v == "yes") {
    out = true;
    return true;
    }
  if(v == "0" || v == "false" || v == "off" || v == "no") {
    out = false;
    return true;
    }
  return false;
  }

inline bool envOrIniBool(const char* envName, const char* iniKey, bool defVal, bool* fromEnv = nullptr) {
  bool parsed = defVal;
  if(parseBool(std::getenv(envName), parsed)) {
    if(fromEnv != nullptr)
      *fromEnv = true;
    return parsed;
    }
  if(fromEnv != nullptr)
    *fromEnv = false;
  if(Settings::exists() && Settings::has("INTERNAL", iniKey))
    return Settings::getI("INTERNAL", iniKey) != 0;
  return defVal;
  }

inline std::optional<bool>& grassOptOverride() {
  static std::optional<bool> v;
  return v;
  }

inline std::optional<bool>& vsmSunEarlyOutOverride() {
  static std::optional<bool> v;
  return v;
  }

inline std::optional<bool>& motionBlurAdaptiveOverride() {
  static std::optional<bool> v;
  return v;
  }

} // namespace detail

inline void setGrassOptOverride(std::optional<bool> v)           { detail::grassOptOverride()           = v; }
inline void setVsmSunEarlyOutOverride(std::optional<bool> v)     { detail::vsmSunEarlyOutOverride()     = v; }
inline void setMotionBlurAdaptiveOverride(std::optional<bool> v) { detail::motionBlurAdaptiveOverride() = v; }

inline bool grassOptEnabled() {
  if(detail::grassOptOverride().has_value())
    return *detail::grassOptOverride();
  static const bool on = detail::envOrIniBool("OPENGOTHIC_GRASS_OPT", "grassOpt", true);
  return on;
  }

inline bool vsmSunEarlyOutEnabled() {
  if(detail::vsmSunEarlyOutOverride().has_value())
    return *detail::vsmSunEarlyOutOverride();
  static const bool on = detail::envOrIniBool("OPENGOTHIC_VSM_SUN_EARLY_OUT", "vsmSunEarlyOut", true);
  return on;
  }

inline bool motionBlurAdaptiveEnabled() {
  if(detail::motionBlurAdaptiveOverride().has_value())
    return *detail::motionBlurAdaptiveOverride();
  static const bool on = detail::envOrIniBool("OPENGOTHIC_MOTION_BLUR_ADAPTIVE", "motionBlurAdaptive", true);
  return on;
  }

inline void logSettings() {
  const auto hasEnv = [](const char* k) {
    const char* v = std::getenv(k);
    return v != nullptr && *v != '\0';
    };
  Tempest::Log::i("render: grass vs opt = ", grassOptEnabled() ? "on" : "off",
                  hasEnv("OPENGOTHIC_GRASS_OPT") ? " by OPENGOTHIC_GRASS_OPT" : " by [INTERNAL] grassOpt");
  Tempest::Log::i("render: vsm sun early out = ", vsmSunEarlyOutEnabled() ? "on" : "off",
                  hasEnv("OPENGOTHIC_VSM_SUN_EARLY_OUT") ? " by OPENGOTHIC_VSM_SUN_EARLY_OUT" : " by [INTERNAL] vsmSunEarlyOut");
  Tempest::Log::i("render: motion blur adaptive = ", motionBlurAdaptiveEnabled() ? "on" : "off",
                  hasEnv("OPENGOTHIC_MOTION_BLUR_ADAPTIVE") ? " by OPENGOTHIC_MOTION_BLUR_ADAPTIVE" : " by [INTERNAL] motionBlurAdaptive");
  }

} // namespace Phase7Opt
