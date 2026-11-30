#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace modkit {

// Mod-UI v1.1 declarative widget tree and persistent HUD model (RPG layer, no Tempest dependency).
struct UiLimits final {
  static constexpr uint32_t MaxDepth       = 6;
  static constexpr uint32_t MaxPanelNodes  = 96;
  static constexpr uint32_t MaxHudNodes    = 24;
  static constexpr uint32_t MaxHudPerMod   = 4;
  static constexpr uint32_t MaxHudTotal    = 12;
  static constexpr int32_t  MinHudWidth    = 120;
  static constexpr int32_t  MaxHudWidth    = 420;
  static constexpr int32_t  DefaultHudW    = 240;
  static constexpr int32_t  MinPanelWidth  = 360;
  static constexpr int32_t  MaxPanelWidth  = 980;
  static constexpr int32_t  MinPanelHeight = 240;
  static constexpr int32_t  MaxPanelHeight = 680;
  };

enum class PanelTone : uint8_t {
  Normal = 0,
  Accent = 1,
  Muted  = 2,
  Good   = 3,
  Warn   = 4,
  };

enum class UiAlign : uint8_t {
  Left   = 0,
  Center = 1,
  Right  = 2,
  };

enum class HudAnchor : uint8_t {
  TopLeft      = 0,
  TopCenter    = 1,
  TopRight     = 2,
  MiddleLeft   = 3,
  MiddleRight  = 4,
  BottomLeft   = 5,
  BottomCenter = 6,
  BottomRight  = 7,
  };

enum class UiNodeKind : uint8_t {
  VStack      = 0,
  HStack      = 1,
  Card        = 2,
  Text        = 3,
  KeyValue    = 4,
  Bar         = 5,
  Badge       = 6,
  Button      = 7,
  ItemPreview = 8,
  Image       = 9,
  Divider     = 10,
  Spacer      = 11,
  };

struct UiNode final {
  UiNodeKind          kind     = UiNodeKind::Text;
  std::string         id;       // button action id (or optional node id)
  std::string         title;    // card header
  std::string         text;     // text, badge, or bar overlay text
  std::string         label;    // kv / bar / button label
  std::string         value;    // kv right-side value
  std::string         itemId;   // canonical item id for ItemPreview
  std::string         texture;  // texture name for Image (Resources::loadTexture)
  PanelTone           tone     = PanelTone::Normal;
  UiAlign             align    = UiAlign::Left;
  float               progress = 0.f;   // [0..1] for Bar
  float               flex     = 1.f;   // horizontal weight inside HStack
  int32_t             gap      = -1;    // < 0 uses theme default
  int32_t             pad      = -1;    // < 0 uses theme default
  int32_t             width    = 0;     // logical px (Image / ItemPreview / fixed slot)
  int32_t             height   = 0;     // logical px (Image / Bar / Spacer)
  int32_t             size     = 0;     // logical px (ItemPreview box or Spacer size)
  bool                wrap     = true;  // multi-line wrapping for Text
  bool                enabled  = true;  // interactive state for Button
  bool                spin     = true;  // Y-axis spin for ItemPreview
  std::vector<UiNode> children;
  };

// Phase 4 v1.0 flat row & action definitions (fully supported in v1.1).
struct PanelRowDef final {
  std::string label;
  std::string value;
  PanelTone   tone = PanelTone::Normal;
  };

struct PanelActionDef final {
  std::string id;
  std::string label;
  bool        enabled = true;
  };

struct PanelSpec final {
  std::string                 id;       // canonical "mod:panel"
  std::string                 title;    // UTF-8 header
  std::string                 subtitle; // optional UTF-8 subheader
  int32_t                     width  = 0; // optional logical px hint (0 = auto)
  int32_t                     height = 0; // optional logical px hint (0 = auto)
  std::vector<PanelRowDef>    rows;     // v1.0 flat rows (still supported)
  std::vector<UiNode>         body;     // v1.1 declarative widget tree (takes precedence over rows when non-empty)
  std::vector<PanelActionDef> actions;  // bottom footer action buttons
  std::string                 ownerMod;
  };

// Mod-UI v1.1 persistent non-interactive HUD widget anchored to a screen safe zone.
struct HudWidgetSpec final {
  std::string         id;                        // canonical "mod:hud_id"
  std::string         ownerMod;
  HudAnchor           anchor  = HudAnchor::TopRight;
  int32_t             order   = 0;               // sort order within the same anchor
  int32_t             width   = UiLimits::DefaultHudW;
  std::string         title;                     // optional compact header
  std::vector<UiNode> body;                      // declarative widget tree (non-interactive)
  bool                visible = true;
  };

inline PanelTone parsePanelTone(std::string_view s) noexcept {
  if(s == "accent") return PanelTone::Accent;
  if(s == "muted")  return PanelTone::Muted;
  if(s == "good")   return PanelTone::Good;
  if(s == "warn")   return PanelTone::Warn;
  return PanelTone::Normal;
  }

inline UiAlign parseUiAlign(std::string_view s) noexcept {
  if(s == "center") return UiAlign::Center;
  if(s == "right")  return UiAlign::Right;
  return UiAlign::Left;
  }

inline HudAnchor parseHudAnchor(std::string_view s) noexcept {
  if(s == "top_left")      return HudAnchor::TopLeft;
  if(s == "top_center")    return HudAnchor::TopCenter;
  if(s == "top_right")     return HudAnchor::TopRight;
  if(s == "middle_left")   return HudAnchor::MiddleLeft;
  if(s == "middle_right")  return HudAnchor::MiddleRight;
  if(s == "bottom_left")   return HudAnchor::BottomLeft;
  if(s == "bottom_center") return HudAnchor::BottomCenter;
  if(s == "bottom_right")  return HudAnchor::BottomRight;
  return HudAnchor::TopRight;
  }

inline std::string_view hudAnchorName(HudAnchor a) noexcept {
  switch(a) {
    case HudAnchor::TopLeft:      return "top_left";
    case HudAnchor::TopCenter:    return "top_center";
    case HudAnchor::TopRight:     return "top_right";
    case HudAnchor::MiddleLeft:   return "middle_left";
    case HudAnchor::MiddleRight:  return "middle_right";
    case HudAnchor::BottomLeft:   return "bottom_left";
    case HudAnchor::BottomCenter: return "bottom_center";
    case HudAnchor::BottomRight:  return "bottom_right";
    }
  return "top_right";
  }

inline bool parseUiNodeKind(std::string_view s, UiNodeKind& out) noexcept {
  if(s == "vstack")       { out = UiNodeKind::VStack;      return true; }
  if(s == "hstack")       { out = UiNodeKind::HStack;      return true; }
  if(s == "card")         { out = UiNodeKind::Card;        return true; }
  if(s == "text")         { out = UiNodeKind::Text;        return true; }
  if(s == "kv")           { out = UiNodeKind::KeyValue;    return true; }
  if(s == "bar")          { out = UiNodeKind::Bar;         return true; }
  if(s == "badge")        { out = UiNodeKind::Badge;       return true; }
  if(s == "button")       { out = UiNodeKind::Button;      return true; }
  if(s == "item_preview") { out = UiNodeKind::ItemPreview; return true; }
  if(s == "image")        { out = UiNodeKind::Image;       return true; }
  if(s == "divider")      { out = UiNodeKind::Divider;     return true; }
  if(s == "spacer")       { out = UiNodeKind::Spacer;      return true; }
  return false;
  }

inline uint32_t countUiNodes(const std::vector<UiNode>& nodes) noexcept {
  uint32_t total = 0;
  for(const auto& n : nodes)
    total += 1u + countUiNodes(n.children);
  return total;
  }

namespace detail {
inline void sanitizeUiNodeList(std::vector<UiNode>& nodes, uint32_t depth,
                               uint32_t& budget, bool allowInteractive) {
  std::vector<UiNode> clean;
  clean.reserve(nodes.size());
  for(auto& n : nodes) {
    if(budget == 0)
      break;
    if(!allowInteractive && (n.kind == UiNodeKind::Button || n.kind == UiNodeKind::ItemPreview))
      continue;
    --budget;
    if(!std::isfinite(n.progress))
      n.progress = 0.f;
    n.progress = std::clamp(n.progress, 0.f, 1.f);
    if(!std::isfinite(n.flex) || n.flex <= 0.f)
      n.flex = 1.f;
    n.flex   = std::clamp(n.flex, 0.1f, 8.f);
    n.gap    = (n.gap >= 0) ? std::clamp(n.gap, 0, 48) : -1;
    n.pad    = (n.pad >= 0) ? std::clamp(n.pad, 0, 48) : -1;
    n.width  = std::clamp(n.width,  0, 512);
    n.height = std::clamp(n.height, 0, 512);
    n.size   = std::clamp(n.size,   0, 256);
    if(depth + 1u >= UiLimits::MaxDepth) {
      n.children.clear();
      } else if(!n.children.empty()) {
      sanitizeUiNodeList(n.children, depth + 1u, budget, allowInteractive);
      }
    clean.push_back(std::move(n));
    }
  nodes = std::move(clean);
  }
} // namespace detail

inline void sanitizePanelSpec(PanelSpec& spec) {
  if(spec.width > 0)
    spec.width = std::clamp(spec.width, UiLimits::MinPanelWidth, UiLimits::MaxPanelWidth);
  if(spec.height > 0)
    spec.height = std::clamp(spec.height, UiLimits::MinPanelHeight, UiLimits::MaxPanelHeight);
  uint32_t budget = UiLimits::MaxPanelNodes;
  detail::sanitizeUiNodeList(spec.body, 0, budget, true);
  }

inline void sanitizeHudSpec(HudWidgetSpec& spec) {
  if(spec.width <= 0)
    spec.width = UiLimits::DefaultHudW;
  spec.width = std::clamp(spec.width, UiLimits::MinHudWidth, UiLimits::MaxHudWidth);
  uint32_t budget = UiLimits::MaxHudNodes;
  detail::sanitizeUiNodeList(spec.body, 0, budget, false);
  }

} // namespace modkit
