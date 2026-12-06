#pragma once

#include <cstdlib>
#include <string_view>

#include "graphics/mesh/clusterlod.h"

#ifndef RT_PROXY_BLAS_NO_SETTINGS
#include "settings.h"
#endif

// Ray-tracing fallback proxy BLAS for ClusterLod hierarchies (.wcb / .clod).
// Phase 1.1 of docs/nanite-geometry-plan.md.
// [INTERNAL] rtProxyBlas=0|1 (default 1); OPENGOTHIC_RT_PROXY_BLAS=0|1 overrides INI.
// When OPENGOTHIC_CLUSTER_LOD_PX<=0 (L0 reference capture) and OPENGOTHIC_RT_PROXY_BLAS
// is not explicitly forced on, falls back to L0 BLAS for reference parity.
namespace RtProxyBlas {

inline ClusterLod::ProxyBudget defaultBudget() {
  ClusterLod::ProxyBudget b;
  b.targetRatio  = 0.05f;
  b.minErrorCm   = 8.0f;
  b.maxErrorCm   = std::numeric_limits<float>::infinity();
  b.minTriangles = 128;
  return b;
  }

inline bool parseBool(const char* raw, bool& out) {
  if(raw==nullptr || *raw=='\0')
    return false;
  const std::string_view sv(raw);
  if(sv=="0" || sv=="false" || sv=="off") {
    out = false;
    return true;
    }
  if(sv=="1" || sv=="true" || sv=="on") {
    out = true;
    return true;
    }
  return false;
  }

inline bool enabledFromEnv(const char* envVal, const char* lodPxEnv, bool settingsEnabled) {
  bool explicitFlag = false;
  if(parseBool(envVal, explicitFlag))
    return explicitFlag;

  if(lodPxEnv!=nullptr && *lodPxEnv!='\0') {
    char* end = nullptr;
    const float v = std::strtof(lodPxEnv, &end);
    if(end!=lodPxEnv && *end=='\0' && v<=0.f)
      return false;
    }
  return settingsEnabled;
  }

#ifndef RT_PROXY_BLAS_NO_SETTINGS
inline bool enabled() {
  const bool settingsEnabled =
      !Settings::has("INTERNAL", "rtProxyBlas") || Settings::getI("INTERNAL", "rtProxyBlas")!=0;
  return enabledFromEnv(std::getenv("OPENGOTHIC_RT_PROXY_BLAS"),
                        std::getenv("OPENGOTHIC_CLUSTER_LOD_PX"),
                        settingsEnabled);
  }
#endif

} // namespace RtProxyBlas
