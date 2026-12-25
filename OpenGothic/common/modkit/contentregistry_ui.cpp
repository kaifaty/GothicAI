#include "contentregistry.h"
#include "contentregistry_internal.h"

#include <rapidjson/document.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace modkit {

namespace {

using PatchSeg = detail::PathSeg;
using detail::expectBool;
using detail::expectFloat;
using detail::expectInt32;
using detail::expectString;
using detail::findMutableWithAlias;
using detail::findWithAlias;
using detail::parsePatchPath;
using detail::strOf;
using detail::strOfAny;

bool parseLayoutValue(const rapidjson::Value& val, std::string& out, std::string_view field, std::string& error) {
  if(val.IsString()) {
    const std::string_view v(val.GetString(), val.GetStringLength());
    if(v.empty() || v == "column" || v == "window") {
      out = v;
      return true;
      }
    }
  error = "'" + std::string(field) + "' must be \"\", \"column\" or \"window\"";
  return false;
  }

bool parseScenesArray(const rapidjson::Value& arr, std::vector<UiSceneDef>& out, std::string_view field, std::string& error) {
  auto fail = [&](const std::string& what) {
    error = "'" + std::string(field) + "': " + what;
    return false;
    };
  auto number = [](const rapidjson::Value& obj, const char* key, float& v) {
    auto it = obj.FindMember(key);
    if(it == obj.MemberEnd())
      return true;
    if(!it->value.IsNumber() || !std::isfinite(float(it->value.GetDouble())))
      return false;
    v = float(it->value.GetDouble());
    return true;
    };
  if(!arr.IsArray())
    return fail("must be an array");
  std::vector<UiSceneDef> ret;
  for(const auto& s : arr.GetArray()) {
    if(!s.IsObject())
      return fail("a scene must be an object");
    UiSceneDef def;
    def.id = strOf(s, "id");
    if(def.id.empty() || std::any_of(ret.begin(), ret.end(), [&](const UiSceneDef& i) { return i.id == def.id; }))
      return fail("every scene needs an 'id' of its own");
    auto at = s.FindMember("at");
    if(at == s.MemberEnd() || !at->value.IsArray() || at->value.Size() != def.at.size())
      return fail(def.id + ": 'at' must be [x, y, z]");
    for(rapidjson::SizeType i = 0; i < at->value.Size(); ++i) {
      const auto& v = at->value[i];
      if(!v.IsNumber() || !std::isfinite(float(v.GetDouble())))
        return fail(def.id + ": 'at' must be [x, y, z]");
      def.at[i] = float(v.GetDouble());
      }
    if(!number(s, "look", def.look) || !number(s, "hour", def.hour) || !(def.hour >= 0.f && def.hour < 24.f))
      return fail(def.id + ": 'look' must be degrees and 'hour' within [0, 24)");
    def.character = strOf(s, "character");
    if(auto it = s.FindMember("pose"); it != s.MemberEnd()) {
      if(!it->value.IsObject())
        return fail(def.id + ": 'pose' must be an object");
      def.poseEnter = strOf(it->value, "enter");
      def.poseHold  = strOf(it->value, "hold");
      if(def.poseEnter.empty() || def.poseHold.empty())
        return fail(def.id + ": 'pose' needs both 'enter' and 'hold'");
      }
    if(auto it = s.FindMember("camera"); it != s.MemberEnd()) {
      auto& c = def.camera;
      if(!it->value.IsObject() || !number(it->value, "back", c.back) || !number(it->value, "side", c.side) ||
         !number(it->value, "up", c.up) || !number(it->value, "pitch", c.pitch))
        return fail(def.id + ": 'camera' holds the numbers back, side, up, pitch");
      }
    ret.push_back(std::move(def));
    }
  out = std::move(ret);
  return true;
  }

bool parseColorValue(const rapidjson::Value& val, UiColorSpec& out,
                     std::string_view field, std::string& error) {
  if(val.IsString()) {
    const std::string_view raw(val.GetString(), val.GetStringLength());
    if(!parseUiColorHex(raw, out)) {
      error = "Invalid hex color in '" + std::string(field) + "': '" + std::string(raw) + "'";
      return false;
      }
    return true;
    }
  if(val.IsUint()) {
    out = UiColorSpec::fromRgba(val.GetUint());
    return true;
    }
  auto clampByte = [](const rapidjson::Value& v, uint8_t& dst) -> bool {
    if(!v.IsInt())
      return false;
    const int iv = v.GetInt();
    dst = static_cast<uint8_t>(std::clamp(iv, 0, 255));
    return true;
    };
  if(val.IsArray() && (val.Size() == 3 || val.Size() == 4)) {
    UiColorSpec c{};
    if(!clampByte(val[0], c.r) || !clampByte(val[1], c.g) || !clampByte(val[2], c.b)) {
      error = "Color array in '" + std::string(field) + "' elements must be ints [0..255]";
      return false;
      }
    if(val.Size() == 4 && !clampByte(val[3], c.a)) {
      error = "Color array alpha in '" + std::string(field) + "' must be int [0..255]";
      return false;
      }
    out = c;
    return true;
    }
  if(val.IsObject()) {
    UiColorSpec c = out;
    if(auto it = val.FindMember("r"); it != val.MemberEnd() && !clampByte(it->value, c.r)) {
      error = "Color object 'r' must be int [0..255]";
      return false;
      }
    if(auto it = val.FindMember("g"); it != val.MemberEnd() && !clampByte(it->value, c.g)) {
      error = "Color object 'g' must be int [0..255]";
      return false;
      }
    if(auto it = val.FindMember("b"); it != val.MemberEnd() && !clampByte(it->value, c.b)) {
      error = "Color object 'b' must be int [0..255]";
      return false;
      }
    if(auto it = val.FindMember("a"); it != val.MemberEnd() && !clampByte(it->value, c.a)) {
      error = "Color object 'a' must be int [0..255]";
      return false;
      }
    out = c;
    return true;
    }
  error = "Color field '" + std::string(field) + "' must be hex string, uint, [r,g,b(,a)], or {r,g,b,a}";
  return false;
  }

bool parseRectValue(const rapidjson::Value& val, UiRectSpec& out,
                    std::string_view field, std::string& error) {
  if(!val.IsObject()) {
    error = "Rect field '" + std::string(field) + "' must be an object";
    return false;
    }
  auto readNum = [&](const char* key, float& dst) -> bool {
    if(auto it = val.FindMember(key); it != val.MemberEnd()) {
      if(!it->value.IsNumber()) {
        error = "Rect field '" + std::string(field) + "." + key + "' must be a number";
        return false;
        }
      dst = float(it->value.GetDouble());
      out.hasRect = true;
      }
    return true;
    };
  if(!readNum("x", out.x) || !readNum("y", out.y) ||
     !readNum("w", out.w) || !readNum("h", out.h) ||
     !readNum("width", out.w) || !readNum("height", out.h) ||
     !readNum("frame_x", out.frameX) || !readNum("frame_y", out.frameY) ||
     !readNum("frame_w", out.frameW) || !readNum("frame_h", out.frameH))
    return false;
  if(auto it = val.FindMember("coord_mode"); it != val.MemberEnd()) {
    if(!it->value.IsString()) {
      error = "Rect 'coord_mode' must be a string";
      return false;
      }
    out.coordMode = parseUiCoordMode(std::string_view(it->value.GetString(), it->value.GetStringLength()));
    out.hasRect   = true;
    }
  if(auto it = val.FindMember("dont_scale_dim"); it != val.MemberEnd() && it->value.IsBool())
    out.dontScaleDim = it->value.GetBool();
  if(auto it = val.FindMember("dont_scale_pos"); it != val.MemberEnd() && it->value.IsBool())
    out.dontScalePos = it->value.GetBool();
  if(auto it = val.FindMember("align_center"); it != val.MemberEnd() && it->value.IsBool())
    out.alignCenter = it->value.GetBool();
  return true;
  }

bool parseFlagsValue(const rapidjson::Value& val, uint32_t& out,
                     std::string_view field, std::string& error) {
  if(val.IsUint()) {
    out = val.GetUint();
    return true;
    }
  auto addToken = [&](std::string_view tok) {
    size_t b = 0;
    size_t e = tok.size();
    while(b < e && std::isspace(static_cast<unsigned char>(tok[b]))) ++b;
    while(e > b && std::isspace(static_cast<unsigned char>(tok[e - 1]))) --e;
    out |= parseUiNodeFlag(tok.substr(b, e - b));
    };
  if(val.IsString()) {
    out = 0u;
    const std::string_view s(val.GetString(), val.GetStringLength());
    size_t pos = 0;
    while(pos < s.size()) {
      size_t sep = s.find('|', pos);
      if(sep == std::string_view::npos)
        sep = s.size();
      addToken(s.substr(pos, sep - pos));
      pos = sep + 1;
      }
    return true;
    }
  if(val.IsArray()) {
    out = 0u;
    for(const auto& el : val.GetArray()) {
      if(!el.IsString()) {
        error = "Flags array element in '" + std::string(field) + "' must be a string";
        return false;
        }
      addToken(std::string_view(el.GetString(), el.GetStringLength()));
      }
    return true;
    }
  error = "Flags field '" + std::string(field) + "' must be uint, pipe string, or string array";
  return false;
  }

bool parseSelectActionsArray(const rapidjson::Value& arr, std::vector<UiSelectAction>& out,
                             std::string_view field, std::string& error) {
  if(!arr.IsArray()) {
    error = "Field '" + std::string(field) + "' must be an array";
    return false;
    }
  out.clear();
  for(const auto& el : arr.GetArray()) {
    UiSelectAction act;
    if(el.IsString()) {
      act.type.assign(el.GetString(), el.GetStringLength());
      act.kind = parseUiSelectActionKind(act.type);
      out.push_back(std::move(act));
      continue;
      }
    if(!el.IsObject()) {
      error = "Action element in '" + std::string(field) + "' must be string or object";
      return false;
      }
    act.type = strOfAny(el, "type", "kind");
    act.arg  = strOfAny(el, "arg", "value");
    if(act.arg.empty())
      act.arg = strOfAny(el, "target", "menu");
    if(act.arg.empty())
      act.arg = strOfAny(el, "sound", "command");
    act.kind = parseUiSelectActionKind(act.type);
    out.push_back(std::move(act));
    }
  return true;
  }

bool parseOptionItem(const rapidjson::Value& el, UiOptionItem& item, std::string& error) {
  if(el.IsString()) {
    item.id    = std::string(el.GetString(), el.GetStringLength());
    item.label = item.id;
    return true;
    }
  if(!el.IsObject()) {
    error = "Option element must be string or object";
    return false;
    }
  item.id    = strOf(el, "id");
  item.label = strOf(el, "label", item.id);
  item.value = strOf(el, "value");
  item.badge = strOf(el, "badge");
  if(auto it = el.FindMember("tone"); it != el.MemberEnd() && it->value.IsString())
    item.tone = parsePanelTone(std::string_view(it->value.GetString(), it->value.GetStringLength()));
  if(auto it = el.FindMember("enabled"); it != el.MemberEnd() && it->value.IsBool())
    item.enabled = it->value.GetBool();
  return true;
  }

bool parseOptionsArray(const rapidjson::Value& arr, std::vector<UiOptionItem>& out,
                       std::string_view field, std::string& error) {
  if(!arr.IsArray()) {
    error = "Options field '" + std::string(field) + "' must be an array";
    return false;
    }
  out.clear();
  for(const auto& el : arr.GetArray()) {
    UiOptionItem item;
    if(!parseOptionItem(el, item, error))
      return false;
    out.push_back(std::move(item));
    }
  return true;
  }

bool parsePanelActionsArray(const rapidjson::Value& arr, std::vector<PanelActionDef>& out,
                            std::string_view field, std::string& error) {
  if(!arr.IsArray()) {
    error = "Actions field '" + std::string(field) + "' must be an array";
    return false;
    }
  out.clear();
  for(const auto& el : arr.GetArray()) {
    if(!el.IsObject()) {
      error = "Action entry in '" + std::string(field) + "' must be an object";
      return false;
      }
    PanelActionDef act;
    act.id    = strOf(el, "id");
    act.label = strOf(el, "label", act.id);
    if(auto it = el.FindMember("enabled"); it != el.MemberEnd() && it->value.IsBool())
      act.enabled = it->value.GetBool();
    out.push_back(std::move(act));
    }
  return true;
  }

bool parseUiNodeObj(const rapidjson::Value& obj, UiNode& out, uint32_t depth, std::string& error) {
  if(depth >= UiLimits::MaxScreenDepth) {
    error = "UI node tree exceeds max depth";
    return false;
    }
  if(!obj.IsObject()) {
    error = "UI node must be an object";
    return false;
    }
  const std::string kindStr = strOfAny(obj, "kind", "type");
  if(!kindStr.empty()) {
    if(!parseUiNodeKind(kindStr, out.kind)) {
      error = "Unknown UiNodeKind '" + kindStr + "'";
      return false;
      }
    }

  out.id          = strOf(obj, "id");
  out.title       = strOf(obj, "title");
  out.text        = strOf(obj, "text");
  out.label       = strOf(obj, "label");
  out.value       = strOf(obj, "value");
  out.itemId      = strOf(obj, "item_id");
  out.texture     = strOf(obj, "texture");
  out.selected    = strOf(obj, "selected");
  out.unit        = strOf(obj, "unit");
  out.placeholder = strOf(obj, "placeholder");
  if(auto it = obj.FindMember("tone"); it != obj.MemberEnd() && it->value.IsString())
    out.tone = parsePanelTone(std::string_view(it->value.GetString(), it->value.GetStringLength()));
  if(auto it = obj.FindMember("align"); it != obj.MemberEnd() && it->value.IsString())
    out.align = parseUiAlign(std::string_view(it->value.GetString(), it->value.GetStringLength()));

  if(auto it = obj.FindMember("progress"); it != obj.MemberEnd() && it->value.IsNumber())
    out.progress = float(it->value.GetDouble());
  if(auto it = obj.FindMember("min_val"); it != obj.MemberEnd() && it->value.IsNumber())
    out.minVal = float(it->value.GetDouble());
  if(auto it = obj.FindMember("max_val"); it != obj.MemberEnd() && it->value.IsNumber())
    out.maxVal = float(it->value.GetDouble());
  if(auto it = obj.FindMember("step"); it != obj.MemberEnd() && it->value.IsNumber())
    out.step = float(it->value.GetDouble());
  if(auto it = obj.FindMember("num_value"); it != obj.MemberEnd() && it->value.IsNumber())
    out.numValue = float(it->value.GetDouble());
  if(auto it = obj.FindMember("flex"); it != obj.MemberEnd() && it->value.IsNumber())
    out.flex = float(it->value.GetDouble());

  if(auto it = obj.FindMember("gap"); it != obj.MemberEnd() && it->value.IsInt())
    out.gap = it->value.GetInt();
  if(auto it = obj.FindMember("pad"); it != obj.MemberEnd() && it->value.IsInt())
    out.pad = it->value.GetInt();
  if(auto it = obj.FindMember("width"); it != obj.MemberEnd() && it->value.IsInt())
    out.width = it->value.GetInt();
  if(auto it = obj.FindMember("height"); it != obj.MemberEnd() && it->value.IsInt())
    out.height = it->value.GetInt();
  if(auto it = obj.FindMember("size"); it != obj.MemberEnd() && it->value.IsInt())
    out.size = it->value.GetInt();
  if(auto it = obj.FindMember("max_length"); it != obj.MemberEnd() && it->value.IsInt())
    out.maxLength = it->value.GetInt();
  if(auto it = obj.FindMember("max_visible"); it != obj.MemberEnd() && it->value.IsInt())
    out.maxVisible = it->value.GetInt();

  if(auto it = obj.FindMember("wrap"); it != obj.MemberEnd() && it->value.IsBool())
    out.wrap = it->value.GetBool();
  if(auto it = obj.FindMember("enabled"); it != obj.MemberEnd() && it->value.IsBool())
    out.enabled = it->value.GetBool();
  if(auto it = obj.FindMember("checked"); it != obj.MemberEnd() && it->value.IsBool())
    out.checked = it->value.GetBool();
  if(auto it = obj.FindMember("spin"); it != obj.MemberEnd() && it->value.IsBool())
    out.spin = it->value.GetBool();

  if(auto it = obj.FindMember("options"); it != obj.MemberEnd()) {
    if(!parseOptionsArray(it->value, out.options, "options", error))
      return false;
    }

  out.bind              = strOf(obj, "bind");
  out.visibleWhen       = strOf(obj, "visible_when");
  out.font              = strOf(obj, "font");
  out.action            = strOf(obj, "action");
  out.onEvent           = strOf(obj, "on_event");
  out.choiceText        = strOf(obj, "choice_text");
  out.gridSource        = strOf(obj, "grid_source");
  out.hideOptionSection = strOf(obj, "hide_option_section");
  out.hideOption        = strOf(obj, "hide_option");
  out.onChange          = strOfAny(obj, "on_change", "on_chg_set_option_section");
  out.onChgAction       = strOfAny(obj, "on_chg_action", "on_chg_set_option");
  out.alphaMode         = strOf(obj, "alpha_mode");

  if(auto it = obj.FindMember("rect"); it != obj.MemberEnd()) {
    if(!parseRectValue(it->value, out.rect, "rect", error))
      return false;
    }
  if(auto it = obj.FindMember("on_select_actions"); it != obj.MemberEnd()) {
    if(!parseSelectActionsArray(it->value, out.onSelectActions, "on_select_actions", error))
      return false;
    }
  if(auto it = obj.FindMember("on_event_actions"); it != obj.MemberEnd()) {
    if(!parseSelectActionsArray(it->value, out.onEventActions, "on_event_actions", error))
      return false;
    }
  if(auto it = obj.FindMember("columns"); it != obj.MemberEnd() && it->value.IsInt())
    out.columns = it->value.GetInt();
  if(auto it = obj.FindMember("slot_size"); it != obj.MemberEnd() && it->value.IsInt())
    out.slotSize = it->value.GetInt();
  if(auto it = obj.FindMember("drag_drop"); it != obj.MemberEnd() && it->value.IsBool())
    out.dragDrop = it->value.GetBool();
  if(auto it = obj.FindMember("show_3d_preview"); it != obj.MemberEnd() && it->value.IsBool())
    out.show3dPreview = it->value.GetBool();
  if(auto it = obj.FindMember("flags"); it != obj.MemberEnd()) {
    if(!parseFlagsValue(it->value, out.flags, "flags", error))
      return false;
    }
  if(auto it = obj.FindMember("hide_on_value"); it != obj.MemberEnd() && it->value.IsInt())
    out.hideOnValue = it->value.GetInt();
  if(auto it = obj.FindMember("alpha"); it != obj.MemberEnd() && it->value.IsInt())
    out.alpha = it->value.GetInt();
  if(auto it = obj.FindMember("open_delay"); it != obj.MemberEnd() && it->value.IsNumber())
    out.openDelay = float(it->value.GetDouble());
  if(auto it = obj.FindMember("open_duration"); it != obj.MemberEnd() && it->value.IsNumber())
    out.openDuration = float(it->value.GetDouble());
  if(auto it = obj.FindMember("size_start_scale"); it != obj.MemberEnd() && it->value.IsNumber())
    out.sizeStartScale = float(it->value.GetDouble());

  if(auto it = obj.FindMember("user_strings"); it != obj.MemberEnd() && it->value.IsArray()) {
    const auto arr = it->value.GetArray();
    for(rapidjson::SizeType i = 0; i < arr.Size() && i < 4; ++i) {
      if(arr[i].IsString())
        out.userStrings[i].assign(arr[i].GetString(), arr[i].GetStringLength());
      }
    }
  if(auto it = obj.FindMember("user_floats"); it != obj.MemberEnd() && it->value.IsArray()) {
    const auto arr = it->value.GetArray();
    for(rapidjson::SizeType i = 0; i < arr.Size() && i < 4; ++i) {
      if(arr[i].IsNumber())
        out.userFloats[i] = float(arr[i].GetDouble());
      }
    }

  if(auto it = obj.FindMember("children"); it != obj.MemberEnd()) {
    if(!it->value.IsArray()) {
      error = "UI node 'children' must be an array";
      return false;
      }
    for(const auto& ch : it->value.GetArray()) {
      UiNode child;
      if(!parseUiNodeObj(ch, child, depth + 1u, error))
        return false;
      out.children.push_back(std::move(child));
      }
    }
  return true;
  }

bool parseUiNodeArray(const rapidjson::Value& arr, std::vector<UiNode>& out,
                      std::string_view field, std::string& error) {
  if(!arr.IsArray()) {
    error = "UI field '" + std::string(field) + "' must be an array";
    return false;
    }
  out.clear();
  for(const auto& el : arr.GetArray()) {
    UiNode node;
    if(!parseUiNodeObj(el, node, 0, error))
      return false;
    out.push_back(std::move(node));
    }
  return true;
  }

bool patchColorPath(UiColorSpec& c, const std::vector<PatchSeg>& segs, size_t idx,
                    const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  if(idx == segs.size())
    return parseColorValue(val, c, fullPath, error);
  if(idx + 1 != segs.size() || segs[idx].index.has_value()) {
    error = "Invalid color path '" + std::string(fullPath) + "'";
    return false;
    }
  int32_t v = 0;
  if(!expectInt32(val, v, fullPath, error))
    return false;
  const uint8_t b = static_cast<uint8_t>(std::clamp(v, 0, 255));
  const std::string& k = segs[idx].key;
  if(k == "r") { c.r = b; return true; }
  if(k == "g") { c.g = b; return true; }
  if(k == "b") { c.b = b; return true; }
  if(k == "a") { c.a = b; return true; }
  error = "Unsupported color component '" + k + "' in '" + std::string(fullPath) + "'";
  return false;
  }

bool patchRectPath(UiRectSpec& r, const std::vector<PatchSeg>& segs, size_t idx,
                   std::string_view op, const rapidjson::Value& val,
                   std::string_view fullPath, std::string& error) {
  if(idx == segs.size()) {
    if(op == "set")
      r = UiRectSpec{};
    return parseRectValue(val, r, fullPath, error);
    }
  if(idx + 1 != segs.size() || segs[idx].index.has_value()) {
    error = "Invalid rect path '" + std::string(fullPath) + "'";
    return false;
    }
  const std::string& k = segs[idx].key;
  if(k == "x")              { r.hasRect = true; return expectFloat(val, r.x, fullPath, error); }
  if(k == "y")              { r.hasRect = true; return expectFloat(val, r.y, fullPath, error); }
  if(k == "w" || k == "width")  { r.hasRect = true; return expectFloat(val, r.w, fullPath, error); }
  if(k == "h" || k == "height") { r.hasRect = true; return expectFloat(val, r.h, fullPath, error); }
  if(k == "frame_x")        { r.hasRect = true; return expectFloat(val, r.frameX, fullPath, error); }
  if(k == "frame_y")        { r.hasRect = true; return expectFloat(val, r.frameY, fullPath, error); }
  if(k == "frame_w")        { r.hasRect = true; return expectFloat(val, r.frameW, fullPath, error); }
  if(k == "frame_h")        { r.hasRect = true; return expectFloat(val, r.frameH, fullPath, error); }
  if(k == "dont_scale_dim") return expectBool(val, r.dontScaleDim, fullPath, error);
  if(k == "dont_scale_pos") return expectBool(val, r.dontScalePos, fullPath, error);
  if(k == "align_center")   return expectBool(val, r.alignCenter, fullPath, error);
  if(k == "coord_mode") {
    std::string modeStr;
    if(!expectString(val, modeStr, fullPath, error))
      return false;
    r.coordMode = parseUiCoordMode(modeStr);
    r.hasRect   = true;
    return true;
    }
  error = "Unsupported rect field '" + k + "' in '" + std::string(fullPath) + "'";
  return false;
  }

UiNode* findNodeMutableById(std::vector<UiNode>& nodes, std::string_view id) {
  for(auto& n : nodes) {
    if(n.id == id)
      return &n;
    if(auto* ch = findNodeMutableById(n.children, id))
      return ch;
    }
  return nullptr;
  }

bool applyUiNodePath(UiNode& node, const std::vector<PatchSeg>& segs, size_t idx,
                     std::string_view op, const rapidjson::Value& val,
                     std::string_view fullPath, std::string& error);

bool applyUiNodeObjectMerge(UiNode& node, const rapidjson::Value& obj,
                              std::string_view fullPath, std::string& error) {
  if(!obj.IsObject()) {
    error = "UI node merge value in '" + std::string(fullPath) + "' must be an object";
    return false;
    }
  for(auto m = obj.MemberBegin(); m != obj.MemberEnd(); ++m) {
    const std::string subKey(m->name.GetString(), m->name.GetStringLength());
    const std::string subPath = std::string(fullPath) + "." + subKey;
    std::vector<PatchSeg> subSegs;
    if(!parsePatchPath(subKey, subSegs, error))
      return false;
    if(!applyUiNodePath(node, subSegs, 0, "merge", m->value, subPath, error))
      return false;
    }
  return true;
  }

bool applyUiNodeListPath(std::vector<UiNode>& nodes, const std::vector<PatchSeg>& segs, size_t idx,
                         std::string_view op, const rapidjson::Value& val,
                         std::string_view fullPath, std::string& error) {
  if(idx == segs.size()) {
    if(op == "array_add") {
      UiNode added;
      if(!parseUiNodeObj(val, added, 0, error))
        return false;
      nodes.push_back(std::move(added));
      return true;
      }
    if(op == "array_remove") {
      if(val.IsUint()) {
        const size_t i = val.GetUint();
        if(i >= nodes.size()) {
          error = "Index out of bounds in array_remove for '" + std::string(fullPath) + "'";
          return false;
          }
        nodes.erase(nodes.begin() + ptrdiff_t(i));
        return true;
        }
      std::string targetId;
      if(!expectString(val, targetId, fullPath, error))
        return false;
      nodes.erase(std::remove_if(nodes.begin(), nodes.end(),
                                 [&](const UiNode& n) { return n.id == targetId; }),
                  nodes.end());
      return true;
      }
    return parseUiNodeArray(val, nodes, fullPath, error);
    }

  if(!segs[idx].index.has_value()) {
    error = "Expected array index in UI node path '" + std::string(fullPath) + "'";
    return false;
    }
  const size_t elemIdx = *segs[idx].index;
  if(elemIdx >= nodes.size()) {
    error = "Node index out of bounds in '" + std::string(fullPath) + "'";
    return false;
    }
  if(idx + 1 == segs.size()) {
    if(op == "merge")
      return applyUiNodeObjectMerge(nodes[elemIdx], val, fullPath, error);
    UiNode replaced;
    if(!parseUiNodeObj(val, replaced, 0, error))
      return false;
    nodes[elemIdx] = std::move(replaced);
    return true;
    }
  return applyUiNodePath(nodes[elemIdx], segs, idx + 1, op, val, fullPath, error);
  }

bool applyUiNodePath(UiNode& node, const std::vector<PatchSeg>& segs, size_t idx,
                     std::string_view op, const rapidjson::Value& val,
                     std::string_view fullPath, std::string& error) {
  if(idx >= segs.size() || segs[idx].index.has_value()) {
    error = "Invalid UI node field path '" + std::string(fullPath) + "'";
    return false;
    }
  const std::string& k = segs[idx].key;
  if(k == "rect")
    return patchRectPath(node.rect, segs, idx + 1, op, val, fullPath, error);
  if(k == "children")
    return applyUiNodeListPath(node.children, segs, idx + 1, op, val, fullPath, error);

  if(k == "user_strings") {
    if(idx + 1 == segs.size()) {
      if(op == "array_add") {
        std::string s;
        if(!expectString(val, s, fullPath, error))
          return false;
        for(auto& slot : node.userStrings) {
          if(slot.empty()) {
            slot = std::move(s);
            return true;
            }
          }
        error = "UI node 'user_strings' all 4 slots are already populated";
        return false;
        }
      if(op == "array_remove") {
        if(val.IsUint()) {
          const size_t i = val.GetUint();
          if(i >= node.userStrings.size()) {
            error = "Index out of bounds in array_remove for '" + std::string(fullPath) + "'";
            return false;
            }
          node.userStrings[i].clear();
          return true;
          }
        std::string target;
        if(!expectString(val, target, fullPath, error))
          return false;
        for(auto& slot : node.userStrings) {
          if(slot == target)
            slot.clear();
          }
        return true;
        }
      if(!val.IsArray()) {
        error = "Patch field '" + std::string(fullPath) + "' must be string array";
        return false;
        }
      const auto arr = val.GetArray();
      if(arr.Size() > node.userStrings.size()) {
        error = "UI node 'user_strings' supports at most 4 entries";
        return false;
        }
      for(auto& slot : node.userStrings)
        slot.clear();
      for(rapidjson::SizeType i = 0; i < arr.Size(); ++i) {
        if(!arr[i].IsString()) {
          error = "Array element in '" + std::string(fullPath) + "' must be string";
          return false;
          }
        node.userStrings[i].assign(arr[i].GetString(), arr[i].GetStringLength());
        }
      return true;
      }
    if(idx + 2 == segs.size() && segs[idx + 1].index.has_value()) {
      const size_t i = *segs[idx + 1].index;
      if(i >= node.userStrings.size()) {
        error = "Index out of bounds in '" + std::string(fullPath) + "' (max 3)";
        return false;
        }
      return expectString(val, node.userStrings[i], fullPath, error);
      }
    error = "Unsupported 'user_strings' patch path '" + std::string(fullPath) + "'";
    return false;
    }

  if(k == "user_floats") {
    if(idx + 1 == segs.size()) {
      if(op == "array_add") {
        float fv = 0.f;
        if(!expectFloat(val, fv, fullPath, error))
          return false;
        for(float& slot : node.userFloats) {
          if(slot == 0.f) {
            slot = fv;
            return true;
            }
          }
        error = "UI node 'user_floats' all 4 slots are already populated";
        return false;
        }
      if(op == "array_remove") {
        if(val.IsUint()) {
          const size_t i = val.GetUint();
          if(i >= node.userFloats.size()) {
            error = "Index out of bounds in array_remove for '" + std::string(fullPath) + "'";
            return false;
            }
          node.userFloats[i] = 0.f;
          return true;
          }
        float fv = 0.f;
        if(!expectFloat(val, fv, fullPath, error))
          return false;
        for(float& slot : node.userFloats) {
          if(slot == fv)
            slot = 0.f;
          }
        return true;
        }
      if(!val.IsArray()) {
        error = "Patch field '" + std::string(fullPath) + "' must be number array";
        return false;
        }
      const auto arr = val.GetArray();
      if(arr.Size() > node.userFloats.size()) {
        error = "UI node 'user_floats' supports at most 4 entries";
        return false;
        }
      node.userFloats.fill(0.f);
      for(rapidjson::SizeType i = 0; i < arr.Size(); ++i) {
        if(!expectFloat(arr[i], node.userFloats[i], fullPath, error))
          return false;
        }
      return true;
      }
    if(idx + 2 == segs.size() && segs[idx + 1].index.has_value()) {
      const size_t i = *segs[idx + 1].index;
      if(i >= node.userFloats.size()) {
        error = "Index out of bounds in '" + std::string(fullPath) + "' (max 3)";
        return false;
        }
      return expectFloat(val, node.userFloats[i], fullPath, error);
      }
    error = "Unsupported 'user_floats' patch path '" + std::string(fullPath) + "'";
    return false;
    }

  if(k == "options") {
    if(idx + 1 == segs.size()) {
      if(op == "array_add") {
        UiOptionItem opt;
        if(!parseOptionItem(val, opt, error))
          return false;
        node.options.push_back(std::move(opt));
        return true;
        }
      if(op == "array_remove") {
        if(val.IsUint()) {
          const size_t i = val.GetUint();
          if(i >= node.options.size()) {
            error = "Index out of bounds in array_remove for '" + std::string(fullPath) + "'";
            return false;
            }
          node.options.erase(node.options.begin() + ptrdiff_t(i));
          return true;
          }
        std::string optId;
        if(!expectString(val, optId, fullPath, error))
          return false;
        node.options.erase(std::remove_if(node.options.begin(), node.options.end(),
                                          [&](const UiOptionItem& o) { return o.id == optId; }),
                           node.options.end());
        return true;
        }
      return parseOptionsArray(val, node.options, fullPath, error);
      }
    }

  if(idx + 1 != segs.size()) {
    error = "Unsupported nested UI node field '" + std::string(fullPath) + "'";
    return false;
    }

  if(k == "kind" || k == "type") {
    std::string s;
    if(!expectString(val, s, fullPath, error)) return false;
    if(!parseUiNodeKind(s, node.kind)) {
      error = "Unknown UiNodeKind '" + s + "'";
      return false;
      }
    return true;
    }
  if(k == "id")            return expectString(val, node.id, fullPath, error);
  if(k == "title")         return expectString(val, node.title, fullPath, error);
  if(k == "text")          return expectString(val, node.text, fullPath, error);
  if(k == "label")         return expectString(val, node.label, fullPath, error);
  if(k == "value")         return expectString(val, node.value, fullPath, error);
  if(k == "item_id")       return expectString(val, node.itemId, fullPath, error);
  if(k == "texture")       return expectString(val, node.texture, fullPath, error);
  if(k == "selected")      return expectString(val, node.selected, fullPath, error);
  if(k == "unit")          return expectString(val, node.unit, fullPath, error);
  if(k == "placeholder")   return expectString(val, node.placeholder, fullPath, error);
  if(k == "bind")          return expectString(val, node.bind, fullPath, error);
  if(k == "visible_when")  return expectString(val, node.visibleWhen, fullPath, error);
  if(k == "font")          return expectString(val, node.font, fullPath, error);
  if(k == "action")        return expectString(val, node.action, fullPath, error);
  if(k == "on_event")      return expectString(val, node.onEvent, fullPath, error);
  if(k == "choice_text")   return expectString(val, node.choiceText, fullPath, error);
  if(k == "grid_source")   return expectString(val, node.gridSource, fullPath, error);
  if(k == "hide_option_section") return expectString(val, node.hideOptionSection, fullPath, error);
  if(k == "hide_option")   return expectString(val, node.hideOption, fullPath, error);
  if(k == "on_change")     return expectString(val, node.onChange, fullPath, error);
  if(k == "on_chg_action") return expectString(val, node.onChgAction, fullPath, error);
  if(k == "alpha_mode")    return expectString(val, node.alphaMode, fullPath, error);
  if(k == "tone") {
    std::string s;
    if(!expectString(val, s, fullPath, error)) return false;
    node.tone = parsePanelTone(s);
    return true;
    }
  if(k == "align") {
    std::string s;
    if(!expectString(val, s, fullPath, error)) return false;
    node.align = parseUiAlign(s);
    return true;
    }
  if(k == "progress")         return expectFloat(val, node.progress, fullPath, error);
  if(k == "min_val")          return expectFloat(val, node.minVal, fullPath, error);
  if(k == "max_val")          return expectFloat(val, node.maxVal, fullPath, error);
  if(k == "step")             return expectFloat(val, node.step, fullPath, error);
  if(k == "num_value")        return expectFloat(val, node.numValue, fullPath, error);
  if(k == "flex")             return expectFloat(val, node.flex, fullPath, error);
  if(k == "open_delay")       return expectFloat(val, node.openDelay, fullPath, error);
  if(k == "open_duration")    return expectFloat(val, node.openDuration, fullPath, error);
  if(k == "size_start_scale") return expectFloat(val, node.sizeStartScale, fullPath, error);
  if(k == "gap")           return expectInt32(val, node.gap, fullPath, error);
  if(k == "pad")           return expectInt32(val, node.pad, fullPath, error);
  if(k == "width")         return expectInt32(val, node.width, fullPath, error);
  if(k == "height")        return expectInt32(val, node.height, fullPath, error);
  if(k == "size")          return expectInt32(val, node.size, fullPath, error);
  if(k == "max_length")    return expectInt32(val, node.maxLength, fullPath, error);
  if(k == "max_visible")   return expectInt32(val, node.maxVisible, fullPath, error);
  if(k == "columns")       return expectInt32(val, node.columns, fullPath, error);
  if(k == "slot_size")     return expectInt32(val, node.slotSize, fullPath, error);
  if(k == "hide_on_value") return expectInt32(val, node.hideOnValue, fullPath, error);
  if(k == "alpha")         return expectInt32(val, node.alpha, fullPath, error);
  if(k == "wrap")            return expectBool(val, node.wrap, fullPath, error);
  if(k == "enabled")         return expectBool(val, node.enabled, fullPath, error);
  if(k == "checked")         return expectBool(val, node.checked, fullPath, error);
  if(k == "spin")            return expectBool(val, node.spin, fullPath, error);
  if(k == "drag_drop")       return expectBool(val, node.dragDrop, fullPath, error);
  if(k == "show_3d_preview") return expectBool(val, node.show3dPreview, fullPath, error);
  if(k == "flags")           return parseFlagsValue(val, node.flags, fullPath, error);
  if(k == "on_select_actions") return parseSelectActionsArray(val, node.onSelectActions, fullPath, error);
  if(k == "on_event_actions")  return parseSelectActionsArray(val, node.onEventActions, fullPath, error);

  error = "Unsupported UI node patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool applyUiThemePath(UiThemeDef& t, const std::vector<PatchSeg>& segs, std::string_view /*op*/,
                      const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  if(segs[0].index.has_value()) {
    error = "Invalid UI theme patch path '" + std::string(fullPath) + "'";
    return false;
    }
  const std::string& k = segs[0].key;
  if(k == "accent_color") return patchColorPath(t.accentColor, segs, 1, val, fullPath, error);
  if(k == "text_color")   return patchColorPath(t.textColor,   segs, 1, val, fullPath, error);
  if(k == "danger_color") return patchColorPath(t.dangerColor, segs, 1, val, fullPath, error);
  if(segs.size() == 1) {
    if(k == "panel_back_tex")  return expectString(val, t.panelBackTex, fullPath, error);
    if(k == "slot_tex")        return expectString(val, t.slotTex, fullPath, error);
    if(k == "selection_tex")   return expectString(val, t.selectionTex, fullPath, error);
    if(k == "slider_knob_tex") return expectString(val, t.sliderKnobTex, fullPath, error);
    if(k == "font_normal")     return expectString(val, t.fontNormal, fullPath, error);
    if(k == "font_highlight")  return expectString(val, t.fontHighlight, fullPath, error);
    if(k == "font_disabled")   return expectString(val, t.fontDisabled, fullPath, error);
    if(k == "font_red")        return expectString(val, t.fontRed, fullPath, error);
    if(k == "padding")         return expectInt32(val, t.padding, fullPath, error);
    if(k == "gap")             return expectInt32(val, t.gap, fullPath, error);
    if(k == "opacity") {
      if(!expectFloat(val, t.opacity, fullPath, error))
        return false;
      t.opacity = std::clamp(t.opacity, 0.f, 1.f);
      return true;
      }
    if(k == "disabled") return expectBool(val, t.disabled, fullPath, error);
    }
  error = "Unsupported UI theme patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool applyUiScreenPath(UiScreenDef& s, const std::vector<PatchSeg>& segs, std::string_view op,
                       const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  if(segs[0].index.has_value()) {
    error = "Invalid UI screen patch path '" + std::string(fullPath) + "'";
    return false;
    }
  const std::string& k = segs[0].key;
  if(k == "bounds") {
    if(!patchRectPath(s.bounds, segs, 1, op, val, fullPath, error))
      return false;
    sanitizeScreenSpec(s);
    return true;
    }
  if(k == "root") {
    if(!applyUiNodeListPath(s.root, segs, 1, op, val, fullPath, error))
      return false;
    sanitizeScreenSpec(s);
    return true;
    }
  if(k == "nodes") {
    if(segs.size() < 2 || segs[1].index.has_value()) {
      error = "UI screen 'nodes.<node_id>(.<field>)' requires node id in '" + std::string(fullPath) + "'";
      return false;
      }
    auto* targetNode = findNodeMutableById(s.root, segs[1].key);
    if(targetNode == nullptr) {
      error = "UI node '" + segs[1].key + "' not found in screen '" + s.id + "'";
      return false;
      }
    if(segs.size() == 2) {
      if(op == "merge") {
        if(!applyUiNodeObjectMerge(*targetNode, val, fullPath, error))
          return false;
        } else {
        UiNode replaced;
        if(!parseUiNodeObj(val, replaced, 0, error))
          return false;
        *targetNode = std::move(replaced);
        }
      sanitizeScreenSpec(s);
      return true;
      }
    if(!applyUiNodePath(*targetNode, segs, 2, op, val, fullPath, error))
      return false;
    sanitizeScreenSpec(s);
    return true;
    }
  if(k == "actions") {
    if(segs.size() == 1) {
      if(op == "array_add") {
        if(!val.IsObject()) { error = "actions array_add requires object"; return false; }
        PanelActionDef act;
        act.id    = strOf(val, "id");
        act.label = strOf(val, "label", act.id);
        if(auto it = val.FindMember("enabled"); it != val.MemberEnd() && it->value.IsBool())
          act.enabled = it->value.GetBool();
        s.actions.push_back(std::move(act));
        return true;
        }
      if(op == "array_remove") {
        if(val.IsUint()) {
          const size_t i = val.GetUint();
          if(i >= s.actions.size()) {
            error = "Index out of bounds in array_remove for '" + std::string(fullPath) + "'";
            return false;
            }
          s.actions.erase(s.actions.begin() + ptrdiff_t(i));
          return true;
          }
        std::string actId;
        if(!expectString(val, actId, fullPath, error)) return false;
        s.actions.erase(std::remove_if(s.actions.begin(), s.actions.end(),
                                       [&](const PanelActionDef& a) { return a.id == actId; }),
                        s.actions.end());
        return true;
        }
      return parsePanelActionsArray(val, s.actions, fullPath, error);
      }
    if(segs.size() == 3 && segs[1].index.has_value() && !segs[2].index.has_value()) {
      const size_t i = *segs[1].index;
      if(i >= s.actions.size()) {
        error = "Action index out of bounds in '" + std::string(fullPath) + "'";
        return false;
        }
      const std::string& af = segs[2].key;
      if(af == "id")      return expectString(val, s.actions[i].id, fullPath, error);
      if(af == "label")   return expectString(val, s.actions[i].label, fullPath, error);
      if(af == "enabled") return expectBool(val, s.actions[i].enabled, fullPath, error);
      }
    error = "Unsupported UI screen actions patch path '" + std::string(fullPath) + "'";
    return false;
    }

  if(segs.size() == 1) {
    if(k == "theme_id") {
      if(!expectString(val, s.themeId, fullPath, error))
        return false;
      s.layoutOutgame.clear(); // a layout has colours of its own: the new theme must be seen
      return true;
      }
    if(k == "layout_outgame")  return parseLayoutValue(val, s.layoutOutgame, fullPath, error);
    if(k == "back_scenes")     return parseScenesArray(val, s.backScenes, fullPath, error);
    if(k == "title")           return expectString(val, s.title, fullPath, error);
    if(k == "back_tex")        return expectString(val, s.backTex, fullPath, error);
    if(k == "back_world")      return expectString(val, s.backWorld, fullPath, error);
    if(k == "music_theme")     return expectString(val, s.musicTheme, fullPath, error);
    if(k == "alpha") {
      if(!expectInt32(val, s.alpha, fullPath, error))
        return false;
      sanitizeScreenSpec(s);
      return true;
      }
    if(k == "event_timer_ms") {
      if(!expectInt32(val, s.eventTimerMs, fullPath, error))
        return false;
      sanitizeScreenSpec(s);
      return true;
      }
    if(k == "default_outgame") return expectInt32(val, s.defaultOutgame, fullPath, error);
    if(k == "default_ingame")  return expectInt32(val, s.defaultIngame, fullPath, error);
    if(k == "flags")           return parseFlagsValue(val, s.flags, fullPath, error);
    if(k == "pause_game")      return expectBool(val, s.pauseGame, fullPath, error);
    if(k == "exclusive")       return expectBool(val, s.exclusive, fullPath, error);
    if(k == "disabled")        return expectBool(val, s.disabled, fullPath, error);
    }
  error = "Unsupported UI screen patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool applyStringPathUi(StringEntryDef& s, const std::vector<PatchSeg>& segs, std::string_view op,
                       const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  const std::string& k = segs[0].key;
  if(segs.size() == 1) {
    if(k == "category") return expectString(val, s.category, fullPath, error);
    if(k == "speaker")  return expectString(val, s.speaker, fullPath, error);
    if(k == "voice")    return expectInt32(val, s.voice, fullPath, error);
    if(k == "audio")    return expectString(val, s.audio, fullPath, error);
    if(k == "disabled") return expectBool(val, s.disabled, fullPath, error);
    if(k == "text") {
      if(val.IsString()) {
        if(op == "set")
          s.text.clear();
        s.text["default"] = std::string(val.GetString(), val.GetStringLength());
        return true;
        }
      if(val.IsObject()) {
        if(op == "set")
          s.text.clear();
        for(auto m = val.MemberBegin(); m != val.MemberEnd(); ++m) {
          if(!m->value.IsString()) {
            error = "String locale text entry must be string";
            return false;
            }
          s.text[std::string(m->name.GetString(), m->name.GetStringLength())] =
            std::string(m->value.GetString(), m->value.GetStringLength());
          }
        return true;
        }
      error = "String entry field 'text' must be string or locale object";
      return false;
      }
    }
  if(k == "text" && segs.size() == 2 && !segs[1].index.has_value()) {
    std::string txt;
    if(!expectString(val, txt, fullPath, error))
      return false;
    s.text[segs[1].key] = std::move(txt);
    return true;
    }
  error = "Unsupported string patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool shouldExpandUiMergeSubObject(std::string_view topKey, const rapidjson::Value& val) {
  if(!val.IsObject())
    return false;
  if(topKey == "nodes" || topKey.rfind("nodes.", 0) == 0)
    return true;
  if(!topKey.empty() && topKey.back() == ']' &&
     (topKey.rfind("root[", 0) == 0 || topKey.find(".children[") != std::string_view::npos))
    return true;
  if(topKey == "rect" || (topKey.size() > 5 && topKey.compare(topKey.size() - 5, 5, ".rect") == 0))
    return true;
  return topKey == "bounds" || topKey == "accent_color" ||
         topKey == "text_color" || topKey == "danger_color" || topKey == "text";
  }

std::string normalizeUiPatchDomain(std::string_view raw) {
  if(raw == "ou" || raw == "svm")
    return "strings";
  if(raw == "chapter")
    return "chapters";
  if(raw == "trigger")
    return "triggers";
  return std::string(raw);
  }

bool isKnownPatchDomain(std::string_view d) {
  return d == "items" || d == "recipes" || d == "quests" || d == "dialogs" ||
         d == "chapters" || d == "triggers" ||
         d == "factions" || d == "guilds" || d == "worlds" || d == "npcs" || d == "mobs" ||
         d == "spells" || d == "statuses" || d == "rules" || d == "trades" ||
         d == "trophies" || d == "placements" || d == "routines" ||
         d == "activities" || d == "strings" ||
         d == "ui_screens" || d == "ui_themes";
  }

} // namespace

bool ContentRegistry::registerUiTheme(UiThemeDef def, std::string& error, bool allowOverride) {
  if(frozen) {
    error = "ContentRegistry is frozen; cannot register ui_theme '" + def.id + "'";
    return false;
    }
  if(!isValidCanonicalId(def.id)) {
    error = "Invalid canonical ui_theme id '" + def.id + "'";
    return false;
    }
  const std::string_view ns = namespaceOf(def.id);
  if(def.ownerMod.empty())
    def.ownerMod = std::string(ns);
  else if(allowOverride) {
    if(ns != def.ownerMod && ns != "gothic" && ns != "base_gothic" && ns != "engine") {
      error = "Mod '" + def.ownerMod + "' cannot override ui_theme '" + def.id + "' in foreign namespace";
      return false;
      }
    } else if(ns != def.ownerMod && !(def.ownerMod == "base_gothic" && ns == "gothic")) {
    error = "Mod '" + def.ownerMod + "' cannot register ui_theme '" + def.id + "' outside its namespace";
    return false;
    }

  if(allowOverride) {
    if(auto it = uiThemesById.find(def.id); it != uiThemesById.end())
      uiThemesById.erase(it);
    if(const auto alias = canonicalAliasId(def.id); !alias.empty()) {
      if(auto it = uiThemesById.find(alias); it != uiThemesById.end())
        uiThemesById.erase(it);
      }
    } else {
    if(uiThemesById.find(def.id) != uiThemesById.end()) {
      error = "Duplicate ui_theme id '" + def.id + "'";
      return false;
      }
    if(const auto alias = canonicalAliasId(def.id); !alias.empty() && uiThemesById.find(alias) != uiThemesById.end()) {
      error = "Duplicate ui_theme alias id '" + def.id + "'";
      return false;
      }
    }

  def.padding = std::max(0, def.padding);
  def.gap     = std::max(0, def.gap);
  if(!std::isfinite(def.opacity))
    def.opacity = 1.f;
  def.opacity = std::clamp(def.opacity, 0.f, 1.f);
  const std::string key = def.id;
  uiThemesById.emplace(key, std::move(def));
  return true;
  }

bool ContentRegistry::registerUiScreen(UiScreenDef def, std::string& error, bool allowOverride) {
  if(frozen) {
    error = "ContentRegistry is frozen; cannot register ui_screen '" + def.id + "'";
    return false;
    }
  def.id = resolveSystemScreenId(def.id);
  if(!isValidCanonicalId(def.id)) {
    error = "Invalid canonical ui_screen id '" + def.id + "'";
    return false;
    }
  const std::string_view ns = namespaceOf(def.id);
  if(def.ownerMod.empty())
    def.ownerMod = std::string(ns);
  else if(allowOverride) {
    if(ns != def.ownerMod && ns != "gothic" && ns != "base_gothic" && ns != "engine") {
      error = "Mod '" + def.ownerMod + "' cannot override ui_screen '" + def.id + "' in foreign namespace";
      return false;
      }
    } else if(ns != def.ownerMod && !(def.ownerMod == "base_gothic" && ns == "gothic")) {
    error = "Mod '" + def.ownerMod + "' cannot register ui_screen '" + def.id + "' outside its namespace";
    return false;
    }

  if(allowOverride) {
    if(auto it = uiScreensById.find(def.id); it != uiScreensById.end())
      uiScreensById.erase(it);
    if(const auto alias = canonicalAliasId(def.id); !alias.empty()) {
      if(auto it = uiScreensById.find(alias); it != uiScreensById.end())
        uiScreensById.erase(it);
      }
    } else {
    if(uiScreensById.find(def.id) != uiScreensById.end()) {
      error = "Duplicate ui_screen id '" + def.id + "'";
      return false;
      }
    if(const auto alias = canonicalAliasId(def.id); !alias.empty() && uiScreensById.find(alias) != uiScreensById.end()) {
      error = "Duplicate ui_screen alias id '" + def.id + "'";
      return false;
      }
    }

  sanitizeScreenSpec(def);
  const std::string key = def.id;
  uiScreensById.emplace(key, std::move(def));
  return true;
  }

const UiScreenDef* ContentRegistry::findUiScreen(std::string_view canonicalId) const {
  const std::string resolved = resolveSystemScreenId(canonicalId);
  auto it = findWithAlias(uiScreensById, resolved);
  return it != uiScreensById.end() ? &it->second : nullptr;
  }

const UiThemeDef* ContentRegistry::findUiTheme(std::string_view canonicalId) const {
  auto it = findWithAlias(uiThemesById, canonicalId);
  return it != uiThemesById.end() ? &it->second : nullptr;
  }

bool ContentRegistry::loadUiJson(const std::string& modId, std::string_view jsonText,
                                 std::string& error, bool allowOverride) {
  if(frozen) {
    error = "ContentRegistry is frozen; cannot load UI JSON";
    return false;
    }
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(jsonText.data(), jsonText.size());
  if(doc.HasParseError() || !doc.IsObject()) {
    error = "Invalid UI JSON for mod '" + modId + "'";
    return false;
    }

  auto themesIt = doc.FindMember("ui_themes");
  if(themesIt == doc.MemberEnd())
    themesIt = doc.FindMember("themes");
  if(themesIt != doc.MemberEnd()) {
    if(!themesIt->value.IsArray()) {
      error = "UI JSON field 'ui_themes' must be an array";
      return false;
      }
    for(const auto& tVal : themesIt->value.GetArray()) {
      if(!tVal.IsObject()) {
        error = "UI theme entry must be an object";
        return false;
        }
      UiThemeDef def;
      def.ownerMod      = modId;
      def.id            = strOf(tVal, "id");
      def.panelBackTex  = strOf(tVal, "panel_back_tex");
      def.slotTex       = strOf(tVal, "slot_tex");
      def.selectionTex  = strOf(tVal, "selection_tex");
      def.sliderKnobTex = strOf(tVal, "slider_knob_tex");
      def.fontNormal    = strOf(tVal, "font_normal");
      def.fontHighlight = strOf(tVal, "font_highlight");
      def.fontDisabled  = strOf(tVal, "font_disabled");
      def.fontRed       = strOf(tVal, "font_red");
      if(auto it = tVal.FindMember("accent_color"); it != tVal.MemberEnd() &&
         !parseColorValue(it->value, def.accentColor, "accent_color", error))
        return false;
      if(auto it = tVal.FindMember("text_color"); it != tVal.MemberEnd() &&
         !parseColorValue(it->value, def.textColor, "text_color", error))
        return false;
      if(auto it = tVal.FindMember("danger_color"); it != tVal.MemberEnd() &&
         !parseColorValue(it->value, def.dangerColor, "danger_color", error))
        return false;
      if(auto it = tVal.FindMember("padding"); it != tVal.MemberEnd() && it->value.IsInt())
        def.padding = it->value.GetInt();
      if(auto it = tVal.FindMember("gap"); it != tVal.MemberEnd() && it->value.IsInt())
        def.gap = it->value.GetInt();
      if(auto it = tVal.FindMember("opacity"); it != tVal.MemberEnd() && it->value.IsNumber())
        def.opacity = float(it->value.GetDouble());
      if(auto it = tVal.FindMember("disabled"); it != tVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(!registerUiTheme(std::move(def), error, allowOverride))
        return false;
      }
    }

  auto screensIt = doc.FindMember("ui_screens");
  if(screensIt == doc.MemberEnd())
    screensIt = doc.FindMember("screens");
  if(screensIt != doc.MemberEnd()) {
    if(!screensIt->value.IsArray()) {
      error = "UI JSON field 'ui_screens' must be an array";
      return false;
      }
    for(const auto& sVal : screensIt->value.GetArray()) {
      if(!sVal.IsObject()) {
        error = "UI screen entry must be an object";
        return false;
        }
      UiScreenDef def;
      def.ownerMod   = modId;
      def.id         = strOf(sVal, "id");
      def.themeId    = strOf(sVal, "theme_id");
      def.title      = strOf(sVal, "title");
      def.backTex    = strOf(sVal, "back_tex");
      def.backWorld  = strOf(sVal, "back_world");
      if(auto it = sVal.FindMember("back_scenes"); it != sVal.MemberEnd() &&
         !parseScenesArray(it->value, def.backScenes, "back_scenes", error))
        return false;
      if(auto it = sVal.FindMember("layout_outgame"); it != sVal.MemberEnd() &&
         !parseLayoutValue(it->value, def.layoutOutgame, "layout_outgame", error))
        return false;
      def.musicTheme = strOf(sVal, "music_theme");
      if(auto it = sVal.FindMember("bounds"); it != sVal.MemberEnd() &&
         !parseRectValue(it->value, def.bounds, "bounds", error))
        return false;
      if(auto it = sVal.FindMember("root"); it != sVal.MemberEnd() &&
         !parseUiNodeArray(it->value, def.root, "root", error))
        return false;
      if(auto it = sVal.FindMember("actions"); it != sVal.MemberEnd() &&
         !parsePanelActionsArray(it->value, def.actions, "actions", error))
        return false;
      if(auto it = sVal.FindMember("alpha"); it != sVal.MemberEnd() && it->value.IsInt())
        def.alpha = it->value.GetInt();
      if(auto it = sVal.FindMember("event_timer_ms"); it != sVal.MemberEnd() && it->value.IsInt())
        def.eventTimerMs = it->value.GetInt();
      if(auto it = sVal.FindMember("flags"); it != sVal.MemberEnd() &&
         !parseFlagsValue(it->value, def.flags, "flags", error))
        return false;
      if(auto it = sVal.FindMember("default_outgame"); it != sVal.MemberEnd() && it->value.IsInt())
        def.defaultOutgame = it->value.GetInt();
      if(auto it = sVal.FindMember("default_ingame"); it != sVal.MemberEnd() && it->value.IsInt())
        def.defaultIngame = it->value.GetInt();
      if(auto it = sVal.FindMember("pause_game"); it != sVal.MemberEnd() && it->value.IsBool())
        def.pauseGame = it->value.GetBool();
      if(auto it = sVal.FindMember("exclusive"); it != sVal.MemberEnd() && it->value.IsBool())
        def.exclusive = it->value.GetBool();
      if(auto it = sVal.FindMember("disabled"); it != sVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(!registerUiScreen(std::move(def), error, allowOverride))
        return false;
      }
    }

  return true;
  }

bool ContentRegistry::loadUiDataStringsJson(const std::string& modId, std::string_view jsonText,
                                            std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen; cannot load UI strings JSON";
    return false;
    }
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(jsonText.data(), jsonText.size());
  if(doc.HasParseError() || !doc.IsObject()) {
    error = "Invalid JSON in strings data file for mod '" + modId + "'";
    return false;
    }

  auto sIt = doc.FindMember("strings");
  if(sIt == doc.MemberEnd())
    return true;
  if(!sIt->value.IsArray()) {
    error = "Field 'strings' must be an array";
    return false;
    }
  for(const auto& val : sIt->value.GetArray()) {
    if(!val.IsObject()) {
      error = "String entry must be an object";
      return false;
      }
    StringEntryDef def;
    def.id       = strOf(val, "id");
    if(modId == "engine" || (modId == "base_gothic" && namespaceOf(def.id) == "gothic"))
      def.ownerMod = std::string(namespaceOf(def.id));
    else
      def.ownerMod = modId;
    def.category = strOf(val, "category", "general");
    def.speaker  = strOf(val, "speaker");
    def.audio    = strOf(val, "audio");
    if(auto it = val.FindMember("voice"); it != val.MemberEnd() && it->value.IsInt())
      def.voice = it->value.GetInt();
    if(auto it = val.FindMember("disabled"); it != val.MemberEnd() && it->value.IsBool())
      def.disabled = it->value.GetBool();
    if(auto tIt = val.FindMember("text"); tIt != val.MemberEnd()) {
      if(tIt->value.IsString()) {
        def.text.emplace("default", std::string(tIt->value.GetString(), tIt->value.GetStringLength()));
        } else if(tIt->value.IsObject()) {
        for(auto m = tIt->value.MemberBegin(); m != tIt->value.MemberEnd(); ++m) {
          if(m->value.IsString()) {
            def.text.emplace(
              std::string(m->name.GetString(), m->name.GetStringLength()),
              std::string(m->value.GetString(), m->value.GetStringLength()));
            }
          }
        } else {
        error = "String entry '" + def.id + "' field 'text' must be a string or locale object";
        return false;
        }
      }
    if(!registerString(std::move(def), error))
      return false;
    }
  return true;
  }

// The layouts of ui/frontmenu.h show no pictures: a screen whose pictures a mod changes leaves its layout.
static std::vector<std::string> pictures(const UiScreenDef& s) {
  std::vector<std::string> ret = {s.backTex};
  for(const auto& n:s.root)
    if(!n.texture.empty())
      ret.push_back(n.texture);
  return ret;
  }

bool ContentRegistry::tryApplyUiPatchEntry(const std::string& modId, std::string_view domainHint,
                                           std::string_view target, std::string_view op,
                                           const void* patchObjPtr, bool uiScopeOnly,
                                           std::vector<std::string>& warnings, std::string& error,
                                           bool& handled) {
  handled = false;
  const auto& pVal = *static_cast<const rapidjson::Value*>(patchObjPtr);

  auto allowDomain = [&](std::string_view d) {
    return domainHint.empty() || domainHint == d;
    };

  const std::string screenTarget = resolveSystemScreenId(target);
  auto screenIt = allowDomain("ui_screens") ? findMutableWithAlias(uiScreensById, screenTarget) : uiScreensById.end();
  auto themeIt  = allowDomain("ui_themes")  ? findMutableWithAlias(uiThemesById, target)        : uiThemesById.end();
  auto stringIt = (uiScopeOnly && allowDomain("strings"))
                    ? findMutableWithAlias(stringsById, target)
                    : stringsById.end();

  std::string resolvedDomain;
  std::string resolvedTargetId;
  if(screenIt != uiScreensById.end())     { resolvedDomain = "ui_screens"; resolvedTargetId = screenIt->first; }
  else if(themeIt != uiThemesById.end())  { resolvedDomain = "ui_themes";  resolvedTargetId = themeIt->first; }
  else if(stringIt != stringsById.end())  { resolvedDomain = "strings";    resolvedTargetId = stringIt->first; }
  else {
    if(domainHint == "ui_screens" || domainHint == "ui_themes") {
      error = "Patch target '" + std::string(target) + "' not found in " + std::string(domainHint);
      return false;
      }
    if(uiScopeOnly) {
      // Non-UI domains (or unloaded OU/SVM strings) are cleanly skipped in UiOnly pre-session scope.
      handled = true;
      return true;
      }
    return true;
    }

  handled = true;
  if(op == "add_ingredient" || op == "remove_ingredient") {
    error = "Op '" + std::string(op) + "' is not valid for domain '" + resolvedDomain + "'";
    return false;
    }

  if(op == "remove") {
    if(resolvedDomain == "ui_screens")     uiScreensById.erase(screenIt);
    else if(resolvedDomain == "ui_themes") uiThemesById.erase(themeIt);
    else if(resolvedDomain == "strings")   stringsById.erase(stringIt);
    recordPatchField(modId, resolvedDomain, resolvedTargetId, "*", "remove", warnings);
    return true;
    }

  if(op == "disable") {
    if(resolvedDomain == "ui_screens")     screenIt->second.disabled = true;
    else if(resolvedDomain == "ui_themes") themeIt->second.disabled  = true;
    else if(resolvedDomain == "strings")   stringIt->second.disabled = true;
    recordPatchField(modId, resolvedDomain, resolvedTargetId, "disabled", "disable", warnings);
    return true;
    }

  auto applyPathValue = [&](const std::string& fieldPath, const rapidjson::Value& val) -> bool {
    std::vector<PatchSeg> segs;
    if(!parsePatchPath(fieldPath, segs, error))
      return false;
    if(resolvedDomain == "ui_screens") {
      auto&      screen = screenIt->second;
      const auto before = pictures(screen);
      if(!applyUiScreenPath(screen, segs, op, val, fieldPath, error))
        return false;
      if(pictures(screen) != before)
        screen.layoutOutgame.clear();
      return true;
      }
    if(resolvedDomain == "ui_themes") {
      if(!applyUiThemePath(themeIt->second, segs, op, val, fieldPath, error))
        return false;
      for(auto& [id, screen] : uiScreensById) // a layout has colours and a font of its own: the change must be seen
        if(screen.themeId == themeIt->first)
          screen.layoutOutgame.clear();
      return true;
      }
    if(resolvedDomain == "strings")    return applyStringPathUi(stringIt->second, segs, op, val, fieldPath, error);
    return false;
    };

  auto applyFieldOrExpandedImpl = [&](auto& self, const std::string& fieldPath, const rapidjson::Value& val) -> bool {
    if(op == "merge" && shouldExpandUiMergeSubObject(fieldPath, val)) {
      for(auto sub = val.MemberBegin(); sub != val.MemberEnd(); ++sub) {
        const std::string subKey(sub->name.GetString(), sub->name.GetStringLength());
        if(!self(self, fieldPath + "." + subKey, sub->value))
          return false;
        }
      return true;
      }
    if(resolvedDomain == "strings" && fieldPath == "text" && val.IsString()) {
      if(!applyPathValue(fieldPath, val))
        return false;
      recordPatchField(modId, resolvedDomain, resolvedTargetId, "text.default", op, warnings);
      return true;
      }
    if(!applyPathValue(fieldPath, val))
      return false;
    recordPatchField(modId, resolvedDomain, resolvedTargetId, fieldPath, op, warnings);
    return true;
    };
  auto applyFieldOrExpanded = [&](const std::string& fieldPath, const rapidjson::Value& val) -> bool {
    return applyFieldOrExpandedImpl(applyFieldOrExpandedImpl, fieldPath, val);
    };

  if(op == "array_add" || op == "array_remove") {
    auto fIt = pVal.FindMember("field");
    auto vIt = pVal.FindMember("value");
    if(fIt == pVal.MemberEnd() || !fIt->value.IsString() || vIt == pVal.MemberEnd()) {
      error = "Patch op '" + std::string(op) + "' for '" + std::string(target) + "' requires 'field' and 'value'";
      return false;
      }
    const std::string fieldPath(fIt->value.GetString(), fIt->value.GetStringLength());
    if(!applyPathValue(fieldPath, vIt->value))
      return false;
    recordPatchField(modId, resolvedDomain, resolvedTargetId, fieldPath, op, warnings);
    return true;
    }

  if(auto fIt = pVal.FindMember("field"); fIt != pVal.MemberEnd()) {
    if(!fIt->value.IsString()) {
      error = "Patch field 'field' for '" + std::string(target) + "' must be a string";
      return false;
      }
    auto vIt = pVal.FindMember("value");
    if(vIt == pVal.MemberEnd()) {
      error = "Patch for '" + std::string(target) + "' with 'field' requires 'value'";
      return false;
      }
    const std::string fieldPath(fIt->value.GetString(), fIt->value.GetStringLength());
    return applyFieldOrExpanded(fieldPath, vIt->value);
    }

  auto setIt = pVal.FindMember("set");
  if(setIt == pVal.MemberEnd() && op == "set")
    setIt = pVal.FindMember("value");
  if(setIt == pVal.MemberEnd() || !setIt->value.IsObject()) {
    error = "Patch for '" + std::string(target) + "' requires object 'set' or 'field'+'value'";
    return false;
    }
  for(auto m = setIt->value.MemberBegin(); m != setIt->value.MemberEnd(); ++m) {
    const std::string fieldPath(m->name.GetString(), m->name.GetStringLength());
    if(!applyFieldOrExpanded(fieldPath, m->value))
      return false;
    }
  return true;
  }

bool ContentRegistry::applyUiPatchesJson(const std::string& modId, std::string_view jsonText,
                                         std::vector<std::string>& warnings, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen; cannot apply UI patches";
    return false;
    }
  rapidjson::Document doc;
  doc.Parse(jsonText.data(), jsonText.size());
  if(doc.HasParseError() || !doc.IsObject()) {
    error = "Invalid JSON in mod patch file";
    return false;
    }

  auto patchesIt = doc.FindMember("patches");
  if(patchesIt == doc.MemberEnd())
    return true;
  if(!patchesIt->value.IsArray()) {
    error = "Field 'patches' must be an array";
    return false;
    }

  for(const auto& pVal : patchesIt->value.GetArray()) {
    if(!pVal.IsObject()) {
      error = "Patch entry must be an object";
      return false;
      }
    std::string domainHint;
    if(auto dIt = pVal.FindMember("domain"); dIt != pVal.MemberEnd()) {
      if(!dIt->value.IsString()) {
        error = "Patch entry field 'domain' must be a string";
        return false;
        }
      domainHint = normalizeUiPatchDomain(std::string_view(dIt->value.GetString(), dIt->value.GetStringLength()));
      if(!isKnownPatchDomain(domainHint)) {
        error = "Unknown patch domain '" + domainHint + "'";
        return false;
        }
      }

    std::string target;
    if(auto tIt = pVal.FindMember("target"); tIt != pVal.MemberEnd()) {
      if(!tIt->value.IsString()) {
        error = "Patch entry field 'target' must be a string";
        return false;
        }
      target.assign(tIt->value.GetString(), tIt->value.GetStringLength());
      } else if(domainHint == "rules") {
      continue;
      } else {
      error = "Patch entry requires string 'target'";
      return false;
      }

    const std::string op = [&]() -> std::string {
      if(auto o = pVal.FindMember("op"); o != pVal.MemberEnd() && o->value.IsString())
        return std::string(o->value.GetString(), o->value.GetStringLength());
      return "merge";
      }();

    const bool isKnownOp = (op == "merge" || op == "set" || op == "remove" ||
                            op == "array_add" || op == "array_remove" || op == "disable" ||
                            op == "add_ingredient" || op == "remove_ingredient");
    if(!isKnownOp) {
      error = "Unsupported patch op '" + op + "' for target '" + target + "'";
      return false;
      }

    if(!domainHint.empty() && domainHint != "ui_screens" && domainHint != "ui_themes" && domainHint != "strings")
      continue;

    bool handled = false;
    if(!tryApplyUiPatchEntry(modId, domainHint, target, op, &pVal, /*uiScopeOnly=*/true,
                             warnings, error, handled))
      return false;
    }
  return true;
  }

bool ContentRegistry::validateUiFreeze(std::string& error) const {
  if(uiScreensById.size() > UiLimits::MaxScreensTotal) {
    error = "Too many registered ui_screens (" + std::to_string(uiScreensById.size()) +
            " > " + std::to_string(UiLimits::MaxScreensTotal) + ")";
    return false;
    }
  if(uiThemesById.size() > UiLimits::MaxThemesTotal) {
    error = "Too many registered ui_themes (" + std::to_string(uiThemesById.size()) +
            " > " + std::to_string(UiLimits::MaxThemesTotal) + ")";
    return false;
    }
  for(const auto& [id, scr] : uiScreensById) {
    if(scr.disabled)
      continue;
    UiScreenDef checked = scr;
    sanitizeScreenSpec(checked);
    const uint32_t nodes = countUiNodes(scr.root);
    if(nodes > UiLimits::MaxScreenNodes) {
      error = "UI screen '" + id + "' exceeds MaxScreenNodes (" + std::to_string(nodes) + ")";
      return false;
      }
    if(scr.alpha != checked.alpha) {
      error = "UI screen '" + id + "' alpha out of range [0..255]";
      return false;
      }
    if(scr.eventTimerMs != checked.eventTimerMs) {
      error = "UI screen '" + id + "' event_timer_ms must be >= 0";
      return false;
      }
    if(scr.bounds.coordMode == UiCoordMode::LogicalPx &&
       (scr.bounds.w > float(UiLimits::MaxScreenWidth) || scr.bounds.h > float(UiLimits::MaxScreenHeight))) {
      error = "UI screen '" + id + "' logical bounds exceed MaxScreenWidth/MaxScreenHeight";
      return false;
      }
    }
  return true;
  }

void ContentRegistry::clearUi() {
  uiScreensById.clear();
  uiThemesById.clear();
  }

} // namespace modkit
