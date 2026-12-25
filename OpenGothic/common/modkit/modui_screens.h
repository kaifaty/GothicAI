#pragma once

#include "modui.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace modkit {

// Declarative system UI screen & theme schemas (Phase M3, RPG layer, zero Tempest dependency).

struct UiColorSpec final {
  uint8_t r = 255;
  uint8_t g = 255;
  uint8_t b = 255;
  uint8_t a = 255;

  constexpr uint32_t rgba() const noexcept {
    return (uint32_t(r) << 24) | (uint32_t(g) << 16) | (uint32_t(b) << 8) | uint32_t(a);
    }

  static constexpr UiColorSpec fromRgba(uint32_t v) noexcept {
    return UiColorSpec{
      uint8_t((v >> 24) & 0xFFu),
      uint8_t((v >> 16) & 0xFFu),
      uint8_t((v >> 8)  & 0xFFu),
      uint8_t(v & 0xFFu)
      };
    }

  bool operator==(const UiColorSpec&) const = default;
  };

inline bool parseUiColorHex(std::string_view raw, UiColorSpec& out) noexcept {
  if(raw.empty())
    return false;
  if(raw.front() == '#')
    raw.remove_prefix(1);
  else if(raw.size() >= 2 && raw[0] == '0' && (raw[1] == 'x' || raw[1] == 'X'))
    raw.remove_prefix(2);
  if(raw.size() != 6 && raw.size() != 8)
    return false;
  auto hexByte = [](char hi, char lo, uint8_t& byteOut) noexcept -> bool {
    auto nibble = [](char c) noexcept -> int {
      if(c >= '0' && c <= '9') return c - '0';
      if(c >= 'a' && c <= 'f') return 10 + (c - 'a');
      if(c >= 'A' && c <= 'F') return 10 + (c - 'A');
      return -1;
      };
    const int h = nibble(hi);
    const int l = nibble(lo);
    if(h < 0 || l < 0)
      return false;
    byteOut = uint8_t((h << 4) | l);
    return true;
    };
  UiColorSpec parsed{};
  if(!hexByte(raw[0], raw[1], parsed.r) ||
     !hexByte(raw[2], raw[3], parsed.g) ||
     !hexByte(raw[4], raw[5], parsed.b))
    return false;
  if(raw.size() == 8) {
    if(!hexByte(raw[6], raw[7], parsed.a))
      return false;
    } else {
    parsed.a = 255;
    }
  out = parsed;
  return true;
  }

struct UiThemeDef final {
  std::string id;
  std::string panelBackTex;
  std::string slotTex;
  std::string selectionTex;
  std::string sliderKnobTex;
  std::string fontNormal;
  std::string fontHighlight;
  std::string fontDisabled;
  std::string fontRed;
  UiColorSpec accentColor{224, 152, 56, 255};
  UiColorSpec textColor{240, 234, 218, 255};
  UiColorSpec dangerColor{216, 68, 52, 255};
  int32_t     padding  = 12;
  int32_t     gap      = 8;
  float       opacity  = 1.f;
  bool        disabled = false;
  std::string ownerMod;
  };

// Where the camera of a scene stands: behind the character by the side he turns his back to, so he is right of the middle.
struct UiSceneCamera final {
  float back  = 235; // cm from him
  float side  = 102;
  float up    = 40;  // over the middle of his body
  float pitch = -1;  // degrees, + looks up
  };

// A place of the world `UiScreenDef::backWorld`, shown behind the screen out of a game
struct UiSceneDef final {
  std::string          id;
  std::array<float,3>  at{};       // cm; a character drops to the ground under it
  float                look = 0;   // what is behind the character: degrees from +Z to +X
  float                hour = 12;  // [0,24), stands still
  std::string          character;  // archetype; empty: nobody
  std::string          poseEnter;  // the animation that takes the pose, and the one that holds it
  std::string          poseHold;
  UiSceneCamera        camera;
  };

struct UiScreenDef final {
  std::string                 id;
  std::string                 themeId;
  std::string                 title;
  std::string                 backTex;
  std::string                 backWorld;
  std::vector<UiSceneDef>     backScenes;    // one of them at random
  std::string                 layoutOutgame; // "", "column" or "window": ui/frontmenu.h
  std::string                 musicTheme;
  UiRectSpec                  bounds;
  std::vector<UiNode>         root;
  std::vector<PanelActionDef> actions;
  int32_t                     alpha          = 255;
  int32_t                     eventTimerMs   = 0;
  uint32_t                    flags          = UiNodeFlag::None;
  int32_t                     defaultOutgame = -1;
  int32_t                     defaultIngame  = -1;
  bool                        pauseGame      = false;
  bool                        exclusive      = false;
  bool                        disabled       = false;
  std::string                 ownerMod;
  };

inline std::string resolveSystemScreenId(std::string_view id) {
  auto eqUpper = [](std::string_view a, std::string_view upperLit) noexcept -> bool {
    if(a.size() != upperLit.size())
      return false;
    for(size_t i = 0; i < a.size(); ++i) {
      const char ch = char(std::toupper(static_cast<unsigned char>(a[i])));
      if(ch != upperLit[i])
        return false;
      }
    return true;
    };

  if(eqUpper(id, "MENU_MAIN"))            return "gothic:main_menu";
  if(eqUpper(id, "MENU_NEW"))             return "gothic:menu_new";
  if(eqUpper(id, "MENU_PAUSE"))           return "gothic:pause_menu";
  if(eqUpper(id, "MENU_SAVEGAME_SAVE"))   return "gothic:save_menu";
  if(eqUpper(id, "MENU_SAVEGAME_LOAD"))   return "gothic:load_menu";
  if(eqUpper(id, "MENU_OPTIONS"))         return "gothic:menu_options";
  if(eqUpper(id, "MENU_OPT_AUDIO"))       return "gothic:menu_opt_audio";
  if(eqUpper(id, "MENU_OPT_VIDEO"))       return "gothic:menu_opt_video";
  if(eqUpper(id, "MENU_OPT_CONTROLS"))    return "gothic:menu_opt_controls";
  if(eqUpper(id, "MENU_OPT_GAME"))        return "gothic:menu_opt_game";
  if(eqUpper(id, "MENU_OPT_PERFORMANCE")) return "gothic:menu_opt_performance";
  if(eqUpper(id, "MENU_LOG"))             return "gothic:journal";
  if(eqUpper(id, "MENU_STATUS"))          return "gothic:status";
  return std::string(id);
  }

inline void sanitizeScreenSpec(UiScreenDef& spec) {
  spec.alpha        = std::clamp(spec.alpha, 0, 255);
  spec.eventTimerMs = std::max(0, spec.eventTimerMs);
  if(!std::isfinite(spec.bounds.x)) spec.bounds.x = 0.f;
  if(!std::isfinite(spec.bounds.y)) spec.bounds.y = 0.f;
  if(!std::isfinite(spec.bounds.w)) spec.bounds.w = 0.f;
  if(!std::isfinite(spec.bounds.h)) spec.bounds.h = 0.f;
  if(spec.bounds.coordMode == UiCoordMode::LogicalPx) {
    if(spec.bounds.w > 0.f)
      spec.bounds.w = std::clamp(spec.bounds.w, 1.f, float(UiLimits::MaxScreenWidth));
    if(spec.bounds.h > 0.f)
      spec.bounds.h = std::clamp(spec.bounds.h, 1.f, float(UiLimits::MaxScreenHeight));
    }
  uint32_t budget = UiLimits::MaxScreenNodes;
  detail::sanitizeUiNodeList(spec.root, 0, budget, true,
                             UiLimits::MaxScreenDepth, UiLimits::MaxScreenWidth);
  }

} // namespace modkit
