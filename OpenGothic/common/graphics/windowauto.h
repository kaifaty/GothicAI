#pragma once

#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>

#include "graphics/windowglow.h"

// Automatic world-wide night window illumination for original & HD Gothic architecture without requiring manual
// materials.json ORM masks (reports/render-features/2026-12-03-window-auto-flame/README.md).
//
// Switches:
//   [INTERNAL] windowAuto=1 (default)
//   OPENGOTHIC_WINDOW_AUTO=0|1|off|on
//   bench `window auto on|off|default`
namespace WindowAuto {

// Must stay in sync with WindowAuto* constants in shader/materials/window_glow.glsl.
enum class Style : uint8_t {
  None            = 0,  // manual materials.json ORM mask, or non-window material
  ShutterStone    = 1,  // NW_CITY_WINDOW_01: stone wall + closed double wooden shutters (slit glow)
  ShutterFachwerk = 2,  // NW_CITY_WINDOW_02/03: fachwerk + closed double shutters (slit glow)
  ShutterSingle   = 3,  // NW_CITY_STONEWALL_WINDOW_01: stone wall + single shutter (perimeter slits)
  LeadedRich      = 4,  // NW_CITY_RICH_WINDOW_01: upper-quarter leaded glass pane + open shutter
  FullLeaded      = 5,  // OBJ_CITY_WINDOWSTONE_01, NW_MONASTERY_WINDOW_09: full-UV leaded/frosted glass
  MonasteryLancet = 6,  // NW_MONASTERY_WINDOW_01/10: tall Gothic stained-glass lancet
  MonasteryRound  = 7,  // NW_MONASTERY_WINDOW_06/11: round & rose stained-glass monastery window
  ShipCabins      = 8,  // NW_SHIP_WALLWINDOWS_01: 4 paladin ship cabin windows with grates
  CellarSquare    = 9,  // NW_CITY_FACHWERKBASEMENT_WINDOW_01: square basement opening
  CellarDiamond   = 10, // NW_CITY_WINDOW_SMALL_01: diagonal diamond cellar opening
  BoardedSlits    = 11, // NW_CITY_WINDOW_SMALL_02: boarded cellar planks (dark gaps between boards)
  OldCampOpening  = 12, // OW_OLDCAMP_WINDOW_01..03, OCODWATORFENSTER: dark stone castle/camp opening
  };

namespace detail {

inline std::string toUpperStem(std::string_view raw) {
  const auto slash = raw.find_last_of("/\\");
  if(slash != std::string_view::npos)
    raw.remove_prefix(slash + 1);
  const auto dot = raw.find_last_of('.');
  if(dot != std::string_view::npos)
    raw = raw.substr(0, dot);
  std::string out;
  out.reserve(raw.size());
  for(char c : raw)
    out.push_back(char(std::toupper(static_cast<unsigned char>(c))));
  if(out.size() > 2 && out[0] == 'S' && out[1] == ':') {
    const auto us = out.find('_', 2);
    if(us != std::string::npos)
      out = out.substr(us + 1);
    }
  return out;
  }

inline bool has(std::string_view s, std::string_view needle) {
  return s.find(needle) != std::string_view::npos;
  }

inline Style classifyOne(std::string_view raw) {
  const std::string s = toUpperStem(raw);
  if(s.empty())
    return Style::None;
  if(!has(s, "WINDOW") && !has(s, "FENSTER"))
    return Style::None;

  // Exclusions: interior walls, alpha-cutout open wooden frames (NW_MISC_WINDOW_*), cloth curtains (WINDOWOODIN)
  if(has(s, "INSIDE") || has(s, "MISC_WINDOW") || has(s, "WINDOWOODIN") ||
     has(s, "WINDFIST") || has(s, "WINDMILL") || has(s, "WHIRLWIND"))
    return Style::None;

  if(has(s, "SHIP_WALLWINDOWS"))
    return Style::ShipCabins;
  if(has(s, "RICH_WINDOW"))
    return Style::LeadedRich;
  if(has(s, "WINDOWSTONE") || has(s, "MONASTERY_WINDOW_09"))
    return Style::FullLeaded;
  if(has(s, "MONASTERY_WINDOW_01") || has(s, "MONASTERY_WINDOW_10"))
    return Style::MonasteryLancet;
  if(has(s, "MONASTERY_WINDOW_06") || has(s, "MONASTERY_WINDOW_11"))
    return Style::MonasteryRound;
  if(has(s, "FACHWERKBASEMENT_WINDOW"))
    return Style::CellarSquare;
  if(has(s, "WINDOW_SMALL_01"))
    return Style::CellarDiamond;
  if(has(s, "WINDOW_SMALL_02"))
    return Style::BoardedSlits;
  if(has(s, "STONEWALL_WINDOW"))
    return Style::ShutterSingle;
  if(has(s, "CITY_WINDOW_01"))
    return Style::ShutterStone;
  if(has(s, "CITY_WINDOW_02") || has(s, "CITY_WINDOW_03"))
    return Style::ShutterFachwerk;
  if(has(s, "OLDCAMP_WINDOW") || has(s, "TORFENSTER"))
    return Style::OldCampOpening;

  return Style::None;
  }

} // namespace detail

inline Style classify(std::string_view matName, std::string_view texName) {
  if(const Style st = detail::classifyOne(texName); st != Style::None)
    return st;
  return detail::classifyOne(matName);
  }

inline bool autoParams(std::string_view matName, std::string_view texName,
                       WindowGlow::Params& outWindow, float& outEmissive) {
  const Style st = classify(matName, texName);
  if(st == Style::None)
    return false;
  WindowGlow::Params p;
  p.on        = true;
  p.autoStyle = uint8_t(st);
  float em    = 0.85f;
  switch(st) {
    case Style::ShutterStone:
      p.lit = 0.62f; p.until = 23.5f; em = 0.90f;
      break;
    case Style::ShutterFachwerk:
      p.lit = 0.64f; p.until = 23.5f; em = 0.95f;
      break;
    case Style::ShutterSingle:
      p.lit = 0.56f; p.until = 23.5f; em = 0.85f;
      break;
    case Style::LeadedRich:
      p.lit = 0.72f; p.until = 24.5f; em = 0.95f;
      break;
    case Style::FullLeaded:
      p.lit = 0.68f; p.until = 24.0f; em = 0.88f;
      break;
    case Style::MonasteryLancet:
      p.lit = 0.86f; p.until = 26.0f; em = 0.92f;
      break;
    case Style::MonasteryRound:
      p.lit = 0.90f; p.until = 26.5f; em = 0.95f;
      break;
    case Style::ShipCabins:
      p.lit = 0.92f; p.until = WindowGlow::Dawn; em = 0.95f;
      break;
    case Style::CellarSquare:
    case Style::CellarDiamond:
      p.lit = 0.44f; p.until = 23.0f; em = 0.58f;
      break;
    case Style::BoardedSlits:
      p.lit = 0.40f; p.until = 23.0f; em = 0.68f;
      break;
    case Style::OldCampOpening:
      p.lit = 0.60f; p.until = 24.5f; em = 0.80f;
      break;
    case Style::None:
      return false;
    }
  outWindow   = p;
  outEmissive = em;
  return true;
  }

struct SwitchState final {
  bool ini = true;
  };

inline SwitchState& switchState() {
  static SwitchState s;
  return s;
  }

inline std::atomic<int>& benchOverride() {
  static std::atomic<int> v{-1}; // -1 = default/ini/env, 0 = off, 1 = on
  return v;
  }

inline bool envSwitch(bool& out) {
  const char* e = std::getenv("OPENGOTHIC_WINDOW_AUTO");
  if(e == nullptr || e[0] == '\0')
    return false;
  const std::string_view v = e;
  if(v == "0" || v == "off" || v == "false") {
    out = false;
    return true;
    }
  if(v == "1" || v == "on" || v == "true") {
    out = true;
    return true;
    }
  return false;
  }

inline void setSwitch(bool ini) {
  switchState().ini = ini;
  }

inline void setBenchSwitch(int mode) {
  benchOverride().store(mode < 0 ? -1 : (mode != 0 ? 1 : 0), std::memory_order_relaxed);
  }

inline bool enabled() {
  const int ov = benchOverride().load(std::memory_order_relaxed);
  if(ov >= 0)
    return ov != 0;
  bool envVal = switchState().ini;
  if(envSwitch(envVal))
    return envVal;
  return switchState().ini;
  }

} // namespace WindowAuto
