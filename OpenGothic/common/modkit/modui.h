#pragma once

#include "utils/utf8.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace modkit {

// Mod-UI v1.4 declarative widget tree, persistent HUD, settings & hotkey registry (RPG layer, no Tempest dependency).
struct UiLimits final {
  static constexpr uint32_t MaxDepth           = 6;
  static constexpr uint32_t MaxPanelNodes      = 96;
  static constexpr uint32_t MaxHudNodes        = 24;
  static constexpr uint32_t MaxHudPerMod              = 4;
  static constexpr uint32_t MaxHudTotal               = 12;
  static constexpr size_t   MaxRegisteredPanelsPerMod = 8;
  static constexpr size_t   MaxRegisteredPanelsTotal  = 48;
  static constexpr size_t   MaxSettingsPerMod         = 16;
  static constexpr size_t   MaxSettingsTotal          = 96;
  static constexpr size_t   MaxHotkeysPerMod          = 6;
  static constexpr size_t   MaxHotkeysTotal           = 24;
  static constexpr size_t   MaxTabsOptions     = 8;
  static constexpr size_t   MaxListItems       = 48;
  static constexpr int32_t  MaxInputLength     = 128;
  static constexpr int32_t  DefaultInputLength = 64;
  static constexpr int32_t  MinListVisible     = 1;
  static constexpr int32_t  MaxListVisible     = 12;
  static constexpr int32_t  DefaultListVisible = 5;
  static constexpr int32_t  MinHudWidth        = 120;
  static constexpr int32_t  MaxHudWidth        = 420;
  static constexpr int32_t  DefaultHudW        = 240;
  static constexpr int32_t  MinPanelWidth      = 360;
  static constexpr int32_t  MaxPanelWidth      = 980;
  static constexpr int32_t  MinPanelHeight     = 240;
  static constexpr int32_t  MaxPanelHeight     = 680;
  static constexpr uint32_t MaxScreenDepth     = 12;
  static constexpr uint32_t MaxScreenNodes     = 512;
  static constexpr size_t   MaxScreensTotal    = 64;
  static constexpr size_t   MaxThemesTotal     = 32;
  static constexpr int32_t  MaxScreenWidth     = 3840;
  static constexpr int32_t  MaxScreenHeight    = 2160;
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
  VStack        = 0,
  HStack        = 1,
  Card          = 2,
  Text          = 3,
  KeyValue      = 4,
  Bar           = 5,
  Badge         = 6,
  Button        = 7,
  ItemPreview   = 8,
  Image         = 9,
  Divider       = 10,
  Spacer        = 11,
  Tabs          = 12,
  List          = 13,
  Toggle        = 14,
  Slider        = 15,
  Input         = 16,
  ItemGrid      = 17,
  SaveSlotList  = 18,
  DocumentView  = 19,
  DialogChoices = 20,
  KeyBind       = 21,
  ChoiceBox     = 22,
  };

enum class UiCoordMode : uint8_t {
  Auto       = 0,
  Normalized = 1,
  Gothic8192 = 2,
  LogicalPx  = 3,
  };

struct UiRectSpec final {
  float       x            = 0.f;
  float       y            = 0.f;
  float       w            = 0.f;
  float       h            = 0.f;
  float       frameX       = 0.f;
  float       frameY       = 0.f;
  float       frameW       = 0.f;
  float       frameH       = 0.f;
  UiCoordMode coordMode    = UiCoordMode::Auto;
  bool        hasRect      = false;
  bool        dontScaleDim = false;
  bool        dontScalePos = false;
  bool        alignCenter  = false;
  };

namespace UiNodeFlag {
inline constexpr uint32_t None               = 0u;
inline constexpr uint32_t Chromakeyed        = 1u << 0;
inline constexpr uint32_t Transparent        = 1u << 1;
inline constexpr uint32_t Selectable         = 1u << 2;
inline constexpr uint32_t Movable            = 1u << 3;
inline constexpr uint32_t Centered           = 1u << 4;
inline constexpr uint32_t Disabled           = 1u << 5;
inline constexpr uint32_t Fade               = 1u << 6;
inline constexpr uint32_t Effects            = 1u << 7;
inline constexpr uint32_t OnlyOutgame        = 1u << 8;
inline constexpr uint32_t OnlyIngame         = 1u << 9;
inline constexpr uint32_t PerfOption         = 1u << 10;
inline constexpr uint32_t Multiline          = 1u << 11;
inline constexpr uint32_t NeedsApply         = 1u << 12;
inline constexpr uint32_t NeedsRestart       = 1u << 13;
inline constexpr uint32_t ExtendedMenu       = 1u << 14;
inline constexpr uint32_t HorSelectable      = 1u << 15;
inline constexpr uint32_t Overtop            = 1u << 16;
inline constexpr uint32_t Exclusive          = 1u << 17;
inline constexpr uint32_t NoAnimation        = 1u << 18;
inline constexpr uint32_t DontScaleDimension = 1u << 19;
inline constexpr uint32_t DontScalePosition  = 1u << 20;
inline constexpr uint32_t AlignCenter        = 1u << 21;
inline constexpr uint32_t ShowInfo           = 1u << 22;
inline constexpr uint32_t HideIfOptionSet    = 1u << 23;
} // namespace UiNodeFlag

enum class UiSelectActionKind : uint8_t {
  None                    = 0,
  Back                    = 1,
  StartMenu               = 2,
  StartItem               = 3,
  Close                   = 4,
  ConCommands             = 5,
  PlaySound               = 6,
  ExecuteCommands         = 7,
  NewGame                 = 8,
  LeaveGame               = 9,
  SaveGameSave            = 10,
  SaveGameLoad            = 11,
  SetDefault              = 12,
  SetAlternative          = 13,
  Video                   = 14,
  ApplyVideoOptions       = 15,
  ApplyPerformanceOptions = 16,
  Custom                  = 17,
  };

struct UiSelectAction final {
  UiSelectActionKind kind = UiSelectActionKind::None;
  std::string        type;
  std::string        arg;
  };

struct UiOptionItem final {
  std::string id;
  std::string label;
  std::string value;
  std::string badge;
  PanelTone   tone    = PanelTone::Normal;
  bool        enabled = true;
  };

struct UiNode final {
  UiNodeKind                kind       = UiNodeKind::Text;
  std::string               id;          // control/action id
  std::string               title;       // card header
  std::string               text;        // text, badge, or bar overlay text
  std::string               label;       // kv / bar / button / toggle / slider / input label
  std::string               value;       // kv right-side value or input text value
  std::string               itemId;      // canonical item id for ItemPreview
  std::string               texture;     // texture name for Image (Resources::loadTexture)
  std::string               selected;    // selected option/item id for Tabs / List
  std::string               unit;        // optional suffix for Slider readout (e.g. " C", "%")
  std::string               placeholder; // placeholder text for Input
  PanelTone                 tone       = PanelTone::Normal;
  UiAlign                   align      = UiAlign::Left;
  float                     progress   = 0.f;   // [0..1] for Bar
  float                     minVal     = 0.f;   // Slider min
  float                     maxVal     = 100.f; // Slider max
  float                     step       = 1.f;   // Slider step (> 0)
  float                     numValue   = 0.f;   // Slider value in [minVal..maxVal]
  float                     flex       = 1.f;   // horizontal weight inside HStack
  int32_t                   gap        = -1;    // < 0 uses theme default
  int32_t                   pad        = -1;    // < 0 uses theme default
  int32_t                   width      = 0;     // logical px (Image / ItemPreview / fixed slot)
  int32_t                   height     = 0;     // logical px (Image / Bar / Spacer)
  int32_t                   size       = 0;     // logical px (ItemPreview box or Spacer size)
  int32_t                   maxLength  = UiLimits::DefaultInputLength; // Input max UTF-8 bytes
  int32_t                   maxVisible = UiLimits::DefaultListVisible; // List visible rows
  bool                      wrap       = true;  // multi-line wrapping for Text
  bool                      enabled    = true;  // interactive state for controls
  bool                      checked    = false; // Toggle state
  bool                      spin       = true;  // Y-axis spin for ItemPreview
  std::vector<UiOptionItem> options;            // Tabs options or List items
  std::vector<UiNode>       children;

  // Phase M3 system UI schema fields.
  std::string                 bind;              // data binding key (e.g. "hero.hp", "dialog.choices")
  std::string                 visibleWhen;       // visibility condition key/expr
  UiRectSpec                  rect;              // explicit position/size spec
  std::string                 font;              // font name/type hint
  std::string                 action;            // primary action ID
  std::string                 onEvent;           // event action hook/id
  std::vector<UiSelectAction> onSelectActions;   // structured select actions
  std::vector<UiSelectAction> onEventActions;    // structured event actions
  std::string                 choiceText;        // G2 CHOICEBOX enum string "Label#Opt0|Opt1"
  int32_t                     columns       = 0; // ItemGrid columns
  int32_t                     slotSize      = 0; // ItemGrid slot pixel size
  std::string                 gridSource;        // ItemGrid source ("player_inv", "other_inv", ...)
  bool                        dragDrop      = false;
  bool                        show3dPreview = false;
  uint32_t                    flags         = UiNodeFlag::None;
  std::string                 hideOptionSection;
  std::string                 hideOption;
  int32_t                     hideOnValue   = 0;
  std::string                 onChange;          // option section (e.g. "GAME", "VIDEO", "KEYS")
  std::string                 onChgAction;       // option key / change action
  std::array<std::string, 4>  userStrings{};
  std::array<float, 4>        userFloats{};
  int32_t                     alpha          = 255;
  std::string                 alphaMode;
  float                       openDelay      = 0.f;
  float                       openDuration   = 0.f;
  float                       sizeStartScale = 1.f;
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

// Mod-UI v1.3/v1.4 user-facing panel entry registered via `ui.register_panel(spec)` for In-Game Mod Hub.
struct RegisteredPanelDef final {
  std::string id;          // canonical "mod:panel"
  std::string ownerMod;
  std::string title;       // UTF-8 display title
  std::string description; // UTF-8 short summary
  std::string category;    // optional category badge (e.g. "Combat", "Trade", "Settings")
  std::string iconItem;    // optional canonical item_id rendered as a spinning 3D preview in Mod Hub
  };

enum class ModSettingKind : uint8_t {
  Toggle = 0,
  Slider = 1,
  Choice = 2,
  };

// Mod-UI v1.4 declarative per-mod setting persisted in ModStateStore (`cfg:<shortId>`).
struct RegisteredSettingDef final {
  std::string               id;          // canonical "mod:key"
  std::string               shortId;     // short key without namespace
  std::string               ownerMod;
  std::string               label;
  std::string               description;
  ModSettingKind            kind        = ModSettingKind::Toggle;
  bool                      defaultBool = false;
  double                    defaultNum  = 0.0;
  std::string               defaultStr;
  float                     minVal      = 0.f;
  float                     maxVal      = 100.f;
  float                     step        = 1.f;
  std::vector<UiOptionItem> options;     // for Choice
  };

// Mod-UI v1.4 user-rebindable mod hotkey persisted in ModStateStore (`hotkey:<shortId>`).
struct RegisteredHotkeyDef final {
  std::string id;         // canonical "mod:hotkey"
  std::string shortId;    // short key without namespace
  std::string ownerMod;
  std::string label;
  std::string description;
  std::string defaultKey; // normalized key from allowedModHotkeys() or empty
  std::string panelId;    // optional canonical panel_id to toggle automatically
  };

// 24 conflict-free keys guaranteed not to collide with Gothic II gameplay, Marvin, voice (`T`), or Mod Hub (`F11`/`Alt+M`).
inline constexpr std::array<std::string_view, 24> AllowedModHotkeys = {
  "F6", "F7", "F8", "F9", "F10",
  "Alt+1", "Alt+2", "Alt+3", "Alt+4", "Alt+5", "Alt+6", "Alt+7", "Alt+8", "Alt+9",
  "Alt+G", "Alt+H", "Alt+J", "Alt+K", "Alt+L", "Alt+N", "Alt+P", "Alt+R", "Alt+U", "Alt+Y",
  };

inline bool isAllowedModHotkey(std::string_view key) noexcept {
  for(const auto k : AllowedModHotkeys)
    if(k == key)
      return true;
  return false;
  }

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
  if(s == "vstack")         { out = UiNodeKind::VStack;        return true; }
  if(s == "hstack")         { out = UiNodeKind::HStack;        return true; }
  if(s == "card")           { out = UiNodeKind::Card;          return true; }
  if(s == "text")           { out = UiNodeKind::Text;          return true; }
  if(s == "kv")             { out = UiNodeKind::KeyValue;      return true; }
  if(s == "bar")            { out = UiNodeKind::Bar;           return true; }
  if(s == "badge")          { out = UiNodeKind::Badge;         return true; }
  if(s == "button")         { out = UiNodeKind::Button;        return true; }
  if(s == "item_preview")   { out = UiNodeKind::ItemPreview;   return true; }
  if(s == "image")          { out = UiNodeKind::Image;         return true; }
  if(s == "divider")        { out = UiNodeKind::Divider;       return true; }
  if(s == "spacer")         { out = UiNodeKind::Spacer;        return true; }
  if(s == "tabs")           { out = UiNodeKind::Tabs;          return true; }
  if(s == "list")           { out = UiNodeKind::List;          return true; }
  if(s == "toggle")         { out = UiNodeKind::Toggle;        return true; }
  if(s == "slider")         { out = UiNodeKind::Slider;        return true; }
  if(s == "input")          { out = UiNodeKind::Input;         return true; }
  if(s == "item_grid")      { out = UiNodeKind::ItemGrid;      return true; }
  if(s == "save_slot_list") { out = UiNodeKind::SaveSlotList;  return true; }
  if(s == "document_view")  { out = UiNodeKind::DocumentView;  return true; }
  if(s == "dialog_choices") { out = UiNodeKind::DialogChoices; return true; }
  if(s == "key_bind" || s == "keybind") { out = UiNodeKind::KeyBind; return true; }
  if(s == "choicebox" || s == "choice_box" || s == "select") { out = UiNodeKind::ChoiceBox; return true; }
  return false;
  }

inline std::string_view uiNodeKindName(UiNodeKind k) noexcept {
  switch(k) {
    case UiNodeKind::VStack:        return "vstack";
    case UiNodeKind::HStack:        return "hstack";
    case UiNodeKind::Card:          return "card";
    case UiNodeKind::Text:          return "text";
    case UiNodeKind::KeyValue:      return "kv";
    case UiNodeKind::Bar:           return "bar";
    case UiNodeKind::Badge:         return "badge";
    case UiNodeKind::Button:        return "button";
    case UiNodeKind::ItemPreview:   return "item_preview";
    case UiNodeKind::Image:         return "image";
    case UiNodeKind::Divider:       return "divider";
    case UiNodeKind::Spacer:        return "spacer";
    case UiNodeKind::Tabs:          return "tabs";
    case UiNodeKind::List:          return "list";
    case UiNodeKind::Toggle:        return "toggle";
    case UiNodeKind::Slider:        return "slider";
    case UiNodeKind::Input:         return "input";
    case UiNodeKind::ItemGrid:      return "item_grid";
    case UiNodeKind::SaveSlotList:  return "save_slot_list";
    case UiNodeKind::DocumentView:  return "document_view";
    case UiNodeKind::DialogChoices: return "dialog_choices";
    case UiNodeKind::KeyBind:       return "key_bind";
    case UiNodeKind::ChoiceBox:     return "choicebox";
    }
  return "text";
  }

inline bool isInteractiveUiNode(UiNodeKind k) noexcept {
  switch(k) {
    case UiNodeKind::Button:
    case UiNodeKind::Tabs:
    case UiNodeKind::List:
    case UiNodeKind::Toggle:
    case UiNodeKind::Slider:
    case UiNodeKind::Input:
    case UiNodeKind::ItemGrid:
    case UiNodeKind::SaveSlotList:
    case UiNodeKind::DocumentView:
    case UiNodeKind::DialogChoices:
    case UiNodeKind::KeyBind:
    case UiNodeKind::ChoiceBox:
      return true;
    default:
      return false;
    }
  }

inline UiCoordMode parseUiCoordMode(std::string_view s) noexcept {
  if(s == "normalized")                      return UiCoordMode::Normalized;
  if(s == "gothic_8192" || s == "8192")      return UiCoordMode::Gothic8192;
  if(s == "logical_px"  || s == "px")        return UiCoordMode::LogicalPx;
  return UiCoordMode::Auto;
  }

inline std::string_view uiCoordModeName(UiCoordMode m) noexcept {
  switch(m) {
    case UiCoordMode::Auto:       return "auto";
    case UiCoordMode::Normalized: return "normalized";
    case UiCoordMode::Gothic8192: return "gothic_8192";
    case UiCoordMode::LogicalPx:  return "logical_px";
    }
  return "auto";
  }

inline uint32_t parseUiNodeFlag(std::string_view s) noexcept {
  if(s == "CHROMAKEYED" || s == "chromakeyed")                   return UiNodeFlag::Chromakeyed;
  if(s == "TRANSPARENT" || s == "transparent")                   return UiNodeFlag::Transparent;
  if(s == "SELECTABLE"  || s == "selectable")                    return UiNodeFlag::Selectable;
  if(s == "MOVABLE"     || s == "movable")                       return UiNodeFlag::Movable;
  if(s == "CENTERED"    || s == "centered")                      return UiNodeFlag::Centered;
  if(s == "DISABLED"    || s == "disabled")                      return UiNodeFlag::Disabled;
  if(s == "FADE"        || s == "fade")                          return UiNodeFlag::Fade;
  if(s == "EFFECTS"     || s == "effects")                       return UiNodeFlag::Effects;
  if(s == "ONLY_OUTGAME" || s == "only_outgame")                 return UiNodeFlag::OnlyOutgame;
  if(s == "ONLY_INGAME"  || s == "only_ingame")                  return UiNodeFlag::OnlyIngame;
  if(s == "PERF_OPTION"  || s == "perf_option")                  return UiNodeFlag::PerfOption;
  if(s == "MULTILINE"    || s == "multiline")                    return UiNodeFlag::Multiline;
  if(s == "NEEDS_APPLY"  || s == "needs_apply")                  return UiNodeFlag::NeedsApply;
  if(s == "NEEDS_RESTART" || s == "needs_restart")               return UiNodeFlag::NeedsRestart;
  if(s == "EXTENDED_MENU" || s == "extended_menu")               return UiNodeFlag::ExtendedMenu;
  if(s == "HOR_SELECTABLE" || s == "hor_selectable")             return UiNodeFlag::HorSelectable;
  if(s == "OVERTOP"      || s == "overtop")                      return UiNodeFlag::Overtop;
  if(s == "EXCLUSIVE"    || s == "exclusive")                    return UiNodeFlag::Exclusive;
  if(s == "NO_ANIMATION" || s == "no_animation")                 return UiNodeFlag::NoAnimation;
  if(s == "DONT_SCALE_DIMENSION" || s == "dont_scale_dimension") return UiNodeFlag::DontScaleDimension;
  if(s == "DONT_SCALE_POSITION"  || s == "dont_scale_position")  return UiNodeFlag::DontScalePosition;
  if(s == "ALIGN_CENTER" || s == "align_center")                 return UiNodeFlag::AlignCenter;
  if(s == "SHOW_INFO"    || s == "show_info")                    return UiNodeFlag::ShowInfo;
  if(s == "HIDE_IF_OPTION_SET" || s == "hide_if_option_set")     return UiNodeFlag::HideIfOptionSet;
  return UiNodeFlag::None;
  }

inline UiSelectActionKind parseUiSelectActionKind(std::string_view s) noexcept {
  if(s == "BACK" || s == "back")                                         return UiSelectActionKind::Back;
  if(s == "START_MENU" || s == "start_menu")                             return UiSelectActionKind::StartMenu;
  if(s == "START_ITEM" || s == "start_item")                             return UiSelectActionKind::StartItem;
  if(s == "CLOSE" || s == "close")                                       return UiSelectActionKind::Close;
  if(s == "CON_COMMANDS" || s == "con_commands")                         return UiSelectActionKind::ConCommands;
  if(s == "PLAY_SOUND" || s == "play_sound")                             return UiSelectActionKind::PlaySound;
  if(s == "EXECUTE_COMMANDS" || s == "execute_commands")                 return UiSelectActionKind::ExecuteCommands;
  if(s == "NEW_GAME" || s == "new_game")                                 return UiSelectActionKind::NewGame;
  if(s == "LEAVE_GAME" || s == "leave_game")                             return UiSelectActionKind::LeaveGame;
  if(s == "SAVEGAME_SAVE" || s == "savegame_save")                       return UiSelectActionKind::SaveGameSave;
  if(s == "SAVEGAME_LOAD" || s == "savegame_load")                       return UiSelectActionKind::SaveGameLoad;
  if(s == "SETDEFAULT" || s == "set_default")                            return UiSelectActionKind::SetDefault;
  if(s == "SETALTERNATIVE" || s == "set_alternative")                    return UiSelectActionKind::SetAlternative;
  if(s == "Video" || s == "VIDEO" || s == "video")                       return UiSelectActionKind::Video;
  if(s == "ApplyVideoOptions" || s == "APPLY_VIDEO_OPTIONS")             return UiSelectActionKind::ApplyVideoOptions;
  if(s == "ApplyPerformanceOptions" || s == "APPLY_PERFORMANCE_OPTIONS") return UiSelectActionKind::ApplyPerformanceOptions;
  if(!s.empty())                                                         return UiSelectActionKind::Custom;
  return UiSelectActionKind::None;
  }

inline float quantizeSliderValue(float minVal, float maxVal, float step, float raw) noexcept {
  if(!std::isfinite(raw))
    raw = minVal;
  const float clamped = std::clamp(raw, minVal, maxVal);
  if(step > 0.f && std::isfinite(step)) {
    const float steps = std::round((clamped - minVal) / step);
    return std::clamp(minVal + steps * step, minVal, maxVal);
    }
  return clamped;
  }

inline uint32_t countUiNodes(const std::vector<UiNode>& nodes) noexcept {
  uint32_t total = 0;
  for(const auto& n : nodes)
    total += 1u + countUiNodes(n.children);
  return total;
  }

namespace detail {
inline void truncateUtf8(std::string& s, size_t maxBytes) {
  if(s.size() <= maxBytes)
    return;
  s.resize(GothicText::prevGrapheme(s,maxBytes+1));
  }

inline void sanitizeUiNodeList(std::vector<UiNode>& nodes, uint32_t depth,
                               uint32_t& budget, bool allowInteractive,
                               uint32_t maxDepth = UiLimits::MaxDepth,
                               int32_t maxExtent = 512) {
  std::vector<UiNode> clean;
  clean.reserve(nodes.size());
  for(auto& n : nodes) {
    if(budget == 0)
      break;
    if(!allowInteractive && (isInteractiveUiNode(n.kind) || n.kind == UiNodeKind::ItemPreview))
      continue;
    --budget;
    if(!std::isfinite(n.progress))
      n.progress = 0.f;
    n.progress = std::clamp(n.progress, 0.f, 1.f);
    if(!std::isfinite(n.flex) || n.flex <= 0.f)
      n.flex = 1.f;
    n.flex     = std::clamp(n.flex, 0.1f, 8.f);
    n.gap      = (n.gap >= 0) ? std::clamp(n.gap, 0, 48) : -1;
    n.pad      = (n.pad >= 0) ? std::clamp(n.pad, 0, 48) : -1;
    n.width    = std::clamp(n.width,  0, maxExtent);
    n.height   = std::clamp(n.height, 0, maxExtent);
    n.size     = std::clamp(n.size,   0, std::max<int32_t>(256, maxExtent));
    n.alpha    = std::clamp(n.alpha,  0, 255);
    n.columns  = std::clamp(n.columns,  0, 32);
    n.slotSize = std::clamp(n.slotSize, 0, 512);
    if(!std::isfinite(n.rect.x))      n.rect.x = 0.f;
    if(!std::isfinite(n.rect.y))      n.rect.y = 0.f;
    if(!std::isfinite(n.rect.w))      n.rect.w = 0.f;
    if(!std::isfinite(n.rect.h))      n.rect.h = 0.f;
    if(!std::isfinite(n.rect.frameX)) n.rect.frameX = 0.f;
    if(!std::isfinite(n.rect.frameY)) n.rect.frameY = 0.f;
    if(!std::isfinite(n.rect.frameW)) n.rect.frameW = 0.f;
    if(!std::isfinite(n.rect.frameH)) n.rect.frameH = 0.f;
    if(!std::isfinite(n.openDelay) || n.openDelay < 0.f)           n.openDelay = 0.f;
    if(!std::isfinite(n.openDuration) || n.openDuration < 0.f)     n.openDuration = 0.f;
    if(!std::isfinite(n.sizeStartScale) || n.sizeStartScale < 0.f) n.sizeStartScale = 1.f;
    for(float& uf : n.userFloats) {
      if(!std::isfinite(uf))
        uf = 0.f;
      }

    if(n.kind == UiNodeKind::Tabs) {
      if(n.options.size() > UiLimits::MaxTabsOptions)
        n.options.resize(UiLimits::MaxTabsOptions);
      if(n.selected.empty() && !n.options.empty())
        n.selected = n.options.front().id;
      } else if(n.kind == UiNodeKind::List) {
      if(n.options.size() > UiLimits::MaxListItems)
        n.options.resize(UiLimits::MaxListItems);
      n.maxVisible = std::clamp(n.maxVisible, UiLimits::MinListVisible, UiLimits::MaxListVisible);
      } else if(n.kind == UiNodeKind::Slider) {
      if(!std::isfinite(n.minVal))
        n.minVal = 0.f;
      if(!std::isfinite(n.maxVal) || n.maxVal <= n.minVal)
        n.maxVal = n.minVal + 100.f;
      if(!std::isfinite(n.step) || n.step <= 0.f)
        n.step = (n.maxVal - n.minVal) / 20.f;
      n.numValue = quantizeSliderValue(n.minVal, n.maxVal, n.step, n.numValue);
      } else if(n.kind == UiNodeKind::Input) {
      n.maxLength = std::clamp(n.maxLength, 1, UiLimits::MaxInputLength);
      truncateUtf8(n.value, size_t(n.maxLength));
      }

    if(depth + 1u >= maxDepth) {
      n.children.clear();
      } else if(!n.children.empty()) {
      sanitizeUiNodeList(n.children, depth + 1u, budget, allowInteractive, maxDepth, maxExtent);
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
