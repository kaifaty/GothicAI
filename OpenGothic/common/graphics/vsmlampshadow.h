#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace VsmLampShadow {

enum class Mode : uint8_t {
  Hard       = 0, // 1 gather/pixel (light_vsm_hard)
  Pcss       = 1, // full blocker-search + Vogel PCSS (light_vsm)
  Stochastic = 2, // MegaLights-style 2-4 gather temporally rotated soft shadows (light_vsm_stochastic)
  };

inline const char* modeName(Mode m) {
  switch(m) {
    case Mode::Hard:       return "hard (one gather)";
    case Mode::Pcss:       return "soft (pcss)";
    case Mode::Stochastic: return "stochastic (2-4 gather)";
    }
  return "soft (pcss)";
  }

inline bool parseSwitch(std::string_view raw, bool& out) {
  while(!raw.empty() && std::isspace(static_cast<unsigned char>(raw.front())))
    raw.remove_prefix(1);
  while(!raw.empty() && std::isspace(static_cast<unsigned char>(raw.back())))
    raw.remove_suffix(1);
  if(raw.empty())
    return false;
  std::string s;
  s.reserve(raw.size());
  for(char c : raw)
    s.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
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

inline bool parseMode(std::string_view raw, Mode& out) {
  while(!raw.empty() && std::isspace(static_cast<unsigned char>(raw.front())))
    raw.remove_prefix(1);
  while(!raw.empty() && std::isspace(static_cast<unsigned char>(raw.back())))
    raw.remove_suffix(1);
  if(raw.empty())
    return false;
  std::string s;
  s.reserve(raw.size());
  for(char c : raw)
    s.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
  if(s=="0" || s=="hard" || s=="off" || s=="false" || s=="no") {
    out = Mode::Hard;
    return true;
    }
  if(s=="1" || s=="pcss" || s=="soft" || s=="on" || s=="true" || s=="yes") {
    out = Mode::Pcss;
    return true;
    }
  if(s=="2" || s=="stochastic" || s=="megalights") {
    out = Mode::Stochastic;
    return true;
    }
  return false;
  }

// Precedence: OPENGOTHIC_VSM_LAMP_STOCHASTIC (explicit enable/kill switch) > OPENGOTHIC_VSM_LAMP_SOFT > [INTERNAL] vsmLampSoft.
inline Mode resolveMode(Mode iniMode, const char* envSoft, const char* envStochastic, bool appleDefault,
                        const char** sourceOut = nullptr) {
  Mode        mode = iniMode;
  const char* src  = " by [INTERNAL] vsmLampSoft";

  if(envSoft!=nullptr && *envSoft!='\0') {
    Mode parsed = mode;
    if(parseMode(envSoft, parsed)) {
      mode = parsed;
      src  = " by OPENGOTHIC_VSM_LAMP_SOFT";
      }
    }
  if(envStochastic!=nullptr && *envStochastic!='\0') {
    bool stoch = false;
    if(parseSwitch(envStochastic, stoch)) {
      if(stoch)
        mode = Mode::Stochastic;
      else if(mode==Mode::Stochastic)
        mode = appleDefault ? Mode::Hard : Mode::Pcss;
      src = " by OPENGOTHIC_VSM_LAMP_STOCHASTIC";
      }
    }
  if(sourceOut!=nullptr)
    *sourceOut = src;
  return mode;
  }

// CPU mirror of outer-annulus stratified blocker probe radius in light.frag (VSM_LAMP_STOCHASTIC).
inline float outerProbeRadius(float xi) {
  return std::sqrt(0.25f + 0.75f * std::clamp(xi, 0.0f, 1.0f));
  }

} // namespace VsmLampShadow
