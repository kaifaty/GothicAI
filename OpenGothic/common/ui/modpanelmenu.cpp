#include "modpanelmenu.h"

#include <Tempest/Painter>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sstream>

#include "gothic.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"
#include "resources.h"
#include "utils/gthfont.h"
#include "utils/keycodec.h"
#include "world/world.h"

using namespace Tempest;

namespace {

void appendUtf8Codepoint(std::string& dst, uint32_t cp, size_t maxBytes) {
  char buf[4] = {};
  size_t len = 0;
  if(cp >= 0x20u && cp <= 0x7Eu) {
    buf[0] = char(cp);
    len = 1;
    } else if(cp >= 0x80u && cp <= 0x7FFu) {
    buf[0] = char(0xC0u | (cp >> 6));
    buf[1] = char(0x80u | (cp & 0x3Fu));
    len = 2;
    } else if(cp >= 0x800u && cp <= 0xFFFFu) {
    buf[0] = char(0xE0u | (cp >> 12));
    buf[1] = char(0x80u | ((cp >> 6) & 0x3Fu));
    buf[2] = char(0x80u | (cp & 0x3Fu));
    len = 3;
    }
  if(len > 0 && dst.size() + len <= maxBytes)
    dst.append(buf, len);
  }

void popLastUtf8Char(std::string& s) {
  if(s.empty())
    return;
  s.pop_back();
  while(!s.empty() && (uint8_t(s.back()) & 0xC0u) == 0x80u)
    s.pop_back();
  }

} // namespace

ModPanelMenu::ModPanelMenu(const KeyCodec& key)
  : keycodec(key) {
  setFocusPolicy(NoFocus);
  backTex = Resources::loadTexture("DLG_CHOICE.TGA");
  slotTex = Resources::loadTexture("INV_SLOT.TGA");
  }

void ModPanelMenu::rebuildControlList(bool preserveSelection) {
  const std::string prevId = (preserveSelection && selectedControl < controlList.size())
      ? controlList[selectedControl].id
      : std::string{};

  controlList.clear();
  if(!currentSpec.body.empty()) {
    std::vector<std::pair<std::string, bool>> inlineCtrls;
    ModUiRenderer::collectControls(currentSpec.body, inlineCtrls);
    for(const auto& [id, en] : inlineCtrls) {
      bool dup = false;
      for(const auto& ex : controlList)
        if(ex.id == id) { dup = true; break; }
      if(!dup)
        controlList.push_back(ControlEntry{id, en});
      }
    }
  for(const auto& act : currentSpec.actions) {
    bool dup = false;
    for(const auto& ex : controlList)
      if(ex.id == act.id) { dup = true; break; }
    if(!dup)
      controlList.push_back(ControlEntry{act.id, act.enabled});
    }

  selectedControl = 0;
  if(!prevId.empty()) {
    for(size_t i = 0; i < controlList.size(); ++i) {
      if(controlList[i].id == prevId && controlList[i].enabled) {
        selectedControl = i;
        return;
        }
      }
    }
  for(size_t i = 0; i < controlList.size(); ++i) {
    if(controlList[i].enabled) {
      selectedControl = i;
      return;
      }
    }
  }

void ModPanelMenu::show(const modkit::PanelSpec& spec) {
  const bool samePanel = active && currentSpec.id == spec.id;
  currentSpec = spec;
  modkit::sanitizePanelSpec(currentSpec);
  hasItemPreview = ModUiRenderer::containsItemPreview(currentSpec.body);
  if(!samePanel) {
    rowScroll      = 0;
    bodyScrollPx   = 0;
    previewSpinDeg = 0.f;
    previewDraws   = 0;
    listScrolls.clear();
    hoveredControlId.clear();
    hoveredSubId.clear();
    editingInputId.clear();
    draftInputText.clear();
    draggingSliderId.clear();
    previewRenderer.reset();
    } else if(!editingInputId.empty()) {
    if(ModUiRenderer::findNodeById(currentSpec.body, editingInputId) == nullptr) {
      editingInputId.clear();
      draftInputText.clear();
      }
    }
  rebuildControlList(samePanel);
  active = !currentSpec.title.empty();
  update();
  }

void ModPanelMenu::close() {
  if(!active)
    return;
  active          = false;
  hasItemPreview  = false;
  currentSpec     = {};
  controlList.clear();
  paintedHits.clear();
  paintedLists.clear();
  listScrolls.clear();
  selectedControl = 0;
  hoveredControlId.clear();
  hoveredSubId.clear();
  editingInputId.clear();
  draftInputText.clear();
  draggingSliderId.clear();
  rowScroll       = 0;
  bodyScrollPx    = 0;
  maxBodyScroll   = 0;
  previewRenderer.reset(true);
  update();
  }

void ModPanelMenu::onWorldChanged() {
  close();
  previewRenderer.reset(true);
  }

void ModPanelMenu::tick(uint64_t dt) {
  if(!active)
    return;
  if(Gothic::inst().world() == nullptr) {
    close();
    return;
    }
  bool needRepaint = false;
  if(hasItemPreview && dt > 0) {
    previewSpinDeg = std::fmod(previewSpinDeg + float(dt) * 0.030f, 360.f);
    needRepaint = true;
    }
  if(!editingInputId.empty() && dt > 0) {
    const bool prevBlink = ((caretClockMs / 500u) % 2u) == 0u;
    caretClockMs += dt;
    const bool nextBlink = ((caretClockMs / 500u) % 2u) == 0u;
    if(prevBlink != nextBlink)
      needRepaint = true;
    }
  if(needRepaint)
    update();
  }

void ModPanelMenu::draw(Encoder<CommandBuffer>& cmd) {
  if(!active || !hasItemPreview)
    return;
  previewRenderer.draw(cmd);
  }

bool ModPanelMenu::benchTriggerAction(std::string_view actionId) {
  if(!active)
    return false;
  for(size_t i = 0; i < controlList.size(); ++i) {
    if(controlList[i].id == actionId) {
      if(!controlList[i].enabled)
        return false;
      selectedControl = i;
      triggerActionById(controlList[i].id, controlList[i].enabled);
      return true;
      }
    }
  return false;
  }

bool ModPanelMenu::benchSetControl(std::string_view controlId, std::string_view rawValue) {
  if(!active)
    return false;
  const auto* node = ModUiRenderer::findNodeById(currentSpec.body, controlId);
  if(node == nullptr || !node->enabled)
    return false;
  selectControlById(controlId);
  switch(node->kind) {
    case modkit::UiNodeKind::Tabs:
    case modkit::UiNodeKind::List: {
      for(const auto& opt : node->options) {
        if(opt.id == rawValue && opt.enabled) {
          emitControlChange(node->id, node->kind, std::string(rawValue));
          return true;
          }
        }
      return false;
      }
    case modkit::UiNodeKind::Toggle: {
      bool next = !node->checked;
      if(rawValue == "true" || rawValue == "1" || rawValue == "on")
        next = true;
      else if(rawValue == "false" || rawValue == "0" || rawValue == "off")
        next = false;
      emitControlChange(node->id, node->kind, next);
      return true;
      }
    case modkit::UiNodeKind::Slider: {
      std::string tmp(rawValue);
      char* endp = nullptr;
      const double parsed = std::strtod(tmp.c_str(), &endp);
      if(endp == tmp.c_str() || !std::isfinite(parsed))
        return false;
      const float q = modkit::quantizeSliderValue(node->minVal, node->maxVal, node->step, float(parsed));
      emitControlChange(node->id, node->kind, double(q));
      return true;
      }
    case modkit::UiNodeKind::Input: {
      std::string txt(rawValue);
      modkit::detail::truncateUtf8(txt, size_t(std::clamp(node->maxLength, 1, modkit::UiLimits::MaxInputLength)));
      emitControlChange(node->id, node->kind, txt);
      return true;
      }
    default:
      return false;
    }
  }

std::string ModPanelMenu::statusSummary() const {
  std::ostringstream oss;
  oss << "active=" << (active ? 1 : 0)
      << " id=" << (currentSpec.id.empty() ? "none" : currentSpec.id)
      << " nodes=" << modkit::countUiNodes(currentSpec.body)
      << " controls=" << controlList.size()
      << " preview_draws=" << previewDraws;
  return oss.str();
  }

void ModPanelMenu::selectControlById(std::string_view id) {
  for(size_t i = 0; i < controlList.size(); ++i) {
    if(controlList[i].id == id) {
      selectedControl = i;
      return;
      }
    }
  }

void ModPanelMenu::moveControl(int delta) {
  if(controlList.empty())
    return;
  const size_t n = controlList.size();
  if(delta < 0)
    selectedControl = (selectedControl == 0) ? (n - 1) : (selectedControl - 1);
  else if(delta > 0)
    selectedControl = (selectedControl + 1) % n;
  Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_BROWSE"));
  update();
  }

void ModPanelMenu::scrollContent(int delta, int mx, int my) {
  if(mx >= 0 && my >= 0) {
    for(const auto& lb : paintedLists) {
      if(lb.maxScroll > 0 && mx >= lb.x && mx <= lb.x + lb.w && my >= lb.y && my <= lb.y + lb.h) {
        int& scr = listScrolls[lb.id];
        const int next = std::clamp(scr + delta, 0, lb.maxScroll);
        if(next != scr) {
          scr = next;
          update();
          }
        return;
        }
      }
    }
  if(!currentSpec.body.empty()) {
    const int step = std::max(16, int(36 * Gothic::interfaceScale(this)));
    const int next = std::clamp(bodyScrollPx + delta * step, 0, std::max(0, maxBodyScroll));
    if(next != bodyScrollPx) {
      bodyScrollPx = next;
      update();
      }
    return;
    }
  if(currentSpec.rows.empty())
    return;
  if(delta < 0 && rowScroll > 0)
    --rowScroll;
  else if(delta > 0 && rowScroll + 1 < currentSpec.rows.size())
    ++rowScroll;
  update();
  }

void ModPanelMenu::triggerActionById(std::string_view actionId, bool enabled) {
  if(!active)
    return;
  if(!enabled) {
    Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_ESC"));
    return;
    }
  auto* world = Gothic::inst().world();
  auto* mh    = world ? world->modHost() : nullptr;
  const std::string panelId = currentSpec.id;
  const std::string actId(actionId);
  Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_SELECT"));
  if(systemActionHandler && systemActionHandler(panelId, actId)) {
    update();
    return;
    }
  if(mh != nullptr && world != nullptr) {
    modkit::RealWorldAdapter adapter(*world);
    mh->dispatchPanelAction(adapter, panelId, actId);
    } else if(actId == "close") {
    close();
    }
  update();
  }

void ModPanelMenu::emitControlChange(std::string_view controlId, modkit::UiNodeKind kind,
                                     const modkit::ItemPropValue& value) {
  if(!active)
    return;
  auto* world = Gothic::inst().world();
  auto* mh    = world ? world->modHost() : nullptr;
  const std::string panelId = currentSpec.id;
  const std::string cid(controlId);
  const std::string_view kindName = modkit::uiNodeKindName(kind);
  if(mh != nullptr && world != nullptr) {
    modkit::RealWorldAdapter adapter(*world);
    mh->dispatchPanelChange(adapter, panelId, cid, kindName, value);
    }
  update();
  }

void ModPanelMenu::commitEditingInput(bool emitEvent) {
  if(editingInputId.empty())
    return;
  const std::string cid = editingInputId;
  const std::string txt = draftInputText;
  editingInputId.clear();
  draftInputText.clear();
  if(emitEvent) {
    Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_SELECT"));
    emitControlChange(cid, modkit::UiNodeKind::Input, txt);
    } else {
    update();
    }
  }

void ModPanelMenu::updateSliderFromX(const ModUiRenderer::ControlHit& hit, int mx, bool playSound) {
  if(!hit.enabled || hit.trackW <= 0)
    return;
  const float frac = std::clamp(float(mx - hit.trackX) / float(hit.trackW), 0.f, 1.f);
  const float raw  = hit.minVal + frac * (hit.maxVal - hit.minVal);
  const float q    = modkit::quantizeSliderValue(hit.minVal, hit.maxVal, hit.step, raw);
  if(std::fabs(q - lastSliderSent) > 1e-4f || playSound) {
    lastSliderSent = q;
    if(playSound)
      Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_BROWSE"));
    emitControlChange(hit.id, modkit::UiNodeKind::Slider, double(q));
    }
  }

void ModPanelMenu::activateFocusedControl() {
  if(!active)
    return;
  if(controlList.empty()) {
    close();
    return;
    }
  if(selectedControl >= controlList.size())
    return;
  const auto entry = controlList[selectedControl];
  if(!entry.enabled) {
    Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_ESC"));
    return;
    }
  if(const auto* node = ModUiRenderer::findNodeById(currentSpec.body, entry.id)) {
    switch(node->kind) {
      case modkit::UiNodeKind::Button:
        triggerActionById(node->id, node->enabled);
        return;
      case modkit::UiNodeKind::Toggle:
        Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_SELECT"));
        emitControlChange(node->id, modkit::UiNodeKind::Toggle, !node->checked);
        return;
      case modkit::UiNodeKind::Input:
        editingInputId = node->id;
        draftInputText = node->value;
        draftMaxLength = node->maxLength;
        caretClockMs   = 0;
        Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_BROWSE"));
        update();
        return;
      case modkit::UiNodeKind::Tabs:
        stepFocusedHorizontal(1);
        return;
      case modkit::UiNodeKind::List: {
        if(!node->options.empty()) {
          size_t idx = 0;
          for(size_t i = 0; i < node->options.size(); ++i)
            if(node->options[i].id == node->selected) { idx = (i + 1) % node->options.size(); break; }
          if(node->options[idx].enabled) {
            Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_SELECT"));
            emitControlChange(node->id, modkit::UiNodeKind::List, node->options[idx].id);
            }
          }
        return;
        }
      case modkit::UiNodeKind::Slider:
        stepFocusedHorizontal(1);
        return;
      default:
        break;
      }
    }
  // Bottom footer action button
  triggerActionById(entry.id, entry.enabled);
  }

bool ModPanelMenu::stepFocusedHorizontal(int delta) {
  if(selectedControl >= controlList.size())
    return false;
  const auto& entry = controlList[selectedControl];
  const auto* node  = ModUiRenderer::findNodeById(currentSpec.body, entry.id);
  if(node == nullptr || !node->enabled)
    return false;
  if(node->kind == modkit::UiNodeKind::Slider) {
    const float next = modkit::quantizeSliderValue(
        node->minVal, node->maxVal, node->step, node->numValue + float(delta) * node->step);
    if(std::fabs(next - node->numValue) > 1e-4f) {
      Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_BROWSE"));
      emitControlChange(node->id, modkit::UiNodeKind::Slider, double(next));
      }
    return true;
    }
  if(node->kind == modkit::UiNodeKind::Tabs && !node->options.empty()) {
    size_t cur = 0;
    for(size_t i = 0; i < node->options.size(); ++i)
      if(node->options[i].id == node->selected) { cur = i; break; }
    const size_t n = node->options.size();
    const size_t next = (delta < 0) ? ((cur == 0) ? (n - 1) : (cur - 1)) : ((cur + 1) % n);
    if(node->options[next].enabled && next != cur) {
      Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_BROWSE"));
      emitControlChange(node->id, modkit::UiNodeKind::Tabs, node->options[next].id);
      }
    return true;
    }
  return false;
  }

void ModPanelMenu::keyDownEvent(KeyEvent& e) {
  if(!active) {
    e.ignore();
    return;
    }
  // Dedicated text-input edit mode: never leak letters to gameplay or close panel on first Esc.
  if(!editingInputId.empty()) {
    if(e.key == Event::K_ESCAPE) {
      Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_ESC"));
      commitEditingInput(false);
      e.accept();
      return;
      }
    if(e.key == Event::K_Return) {
      commitEditingInput(true);
      e.accept();
      return;
      }
    if(e.key == Event::K_Back) {
      popLastUtf8Char(draftInputText);
      caretClockMs = 0;
      update();
      e.accept();
      return;
      }
    if(e.code >= 0x20u && e.code != 0x7Fu) {
      appendUtf8Codepoint(draftInputText, uint32_t(e.code),
                          size_t(std::clamp(draftMaxLength, 1, modkit::UiLimits::MaxInputLength)));
      caretClockMs = 0;
      update();
      }
    e.accept();
    return;
    }

  const auto act = keycodec.tr(e);
  if(e.key == Event::K_ESCAPE || act == KeyCodec::Escape || act == KeyCodec::Inventory) {
    Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_ESC"));
    close();
    e.accept();
    return;
    }
  if(e.key == Event::K_Left || act == KeyCodec::Left || act == KeyCodec::RotateL) {
    if(!stepFocusedHorizontal(-1))
      moveControl(-1);
    e.accept();
    return;
    }
  if(e.key == Event::K_Right || act == KeyCodec::Right || act == KeyCodec::RotateR) {
    if(!stepFocusedHorizontal(1))
      moveControl(1);
    e.accept();
    return;
    }
  if(e.key == Event::K_Tab) {
    moveControl(1);
    e.accept();
    return;
    }
  if(e.key == Event::K_Up || act == KeyCodec::Forward) {
    if(!currentSpec.body.empty() && maxBodyScroll > 0)
      scrollContent(-1);
    else if(!controlList.empty() && currentSpec.rows.size() <= 8)
      moveControl(-1);
    else
      scrollContent(-1);
    e.accept();
    return;
    }
  if(e.key == Event::K_Down || act == KeyCodec::Back) {
    if(!currentSpec.body.empty() && maxBodyScroll > 0)
      scrollContent(1);
    else if(!controlList.empty() && currentSpec.rows.size() <= 8)
      moveControl(1);
    else
      scrollContent(1);
    e.accept();
    return;
    }
  if(e.key == Event::K_Return || act == KeyCodec::ActionGeneric) {
    activateFocusedControl();
    e.accept();
    return;
    }
  e.accept();
  }

void ModPanelMenu::keyRepeatEvent(KeyEvent& e) {
  if(!active) {
    e.ignore();
    return;
    }
  if(!editingInputId.empty()) {
    keyDownEvent(e);
    return;
    }
  const auto act = keycodec.tr(e);
  if(e.key == Event::K_Up || act == KeyCodec::Forward)
    scrollContent(-1);
  else if(e.key == Event::K_Down || act == KeyCodec::Back)
    scrollContent(1);
  else if(e.key == Event::K_Left || act == KeyCodec::Left) {
    if(!stepFocusedHorizontal(-1))
      moveControl(-1);
    }
  else if(e.key == Event::K_Right || act == KeyCodec::Right) {
    if(!stepFocusedHorizontal(1))
      moveControl(1);
    }
  e.accept();
  }

void ModPanelMenu::keyUpEvent(KeyEvent& e) {
  if(active)
    e.accept();
  }

int ModPanelMenu::hitControlAt(int mx, int my) const {
  for(size_t i = 0; i < paintedHits.size(); ++i) {
    const auto& r = paintedHits[i];
    if(mx >= r.x && mx <= r.x + r.w && my >= r.y && my <= r.y + r.h)
      return int(i);
    }
  return -1;
  }

void ModPanelMenu::mouseDownEvent(MouseEvent& e) {
  if(!active) {
    e.ignore();
    return;
    }
  if(e.button == Event::ButtonRight) {
    if(!editingInputId.empty()) {
      commitEditingInput(false);
      e.accept();
      return;
      }
    Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_ESC"));
    close();
    e.accept();
    return;
    }
  if(e.button == Event::ButtonLeft) {
    const int hi = hitControlAt(e.x, e.y);
    if(hi < 0) {
      if(!editingInputId.empty())
        commitEditingInput(true);
      e.accept();
      return;
      }
    const auto hit = paintedHits[size_t(hi)];
    if(!editingInputId.empty() && (hit.kind != modkit::UiNodeKind::Input || hit.id != editingInputId))
      commitEditingInput(true);

    selectControlById(hit.id);
    if(!hit.enabled) {
      Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_ESC"));
      e.accept();
      return;
      }
    switch(hit.kind) {
      case modkit::UiNodeKind::Button:
        triggerActionById(hit.id, hit.enabled);
        break;
      case modkit::UiNodeKind::Tabs:
        Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_BROWSE"));
        emitControlChange(hit.id, modkit::UiNodeKind::Tabs, hit.subId);
        break;
      case modkit::UiNodeKind::List:
        Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_SELECT"));
        emitControlChange(hit.id, modkit::UiNodeKind::List, hit.subId);
        break;
      case modkit::UiNodeKind::Toggle:
        Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_SELECT"));
        emitControlChange(hit.id, modkit::UiNodeKind::Toggle, !hit.checked);
        break;
      case modkit::UiNodeKind::Slider:
        draggingSliderId = hit.id;
        lastSliderSent   = hit.numVal;
        updateSliderFromX(hit, e.x, true);
        break;
      case modkit::UiNodeKind::Input:
        if(editingInputId != hit.id) {
          editingInputId = hit.id;
          draftInputText = hit.textVal;
          draftMaxLength = hit.maxLength;
          caretClockMs   = 0;
          Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_BROWSE"));
          update();
          }
        break;
      default:
        break;
      }
    }
  e.accept();
  }

void ModPanelMenu::mouseDragEvent(MouseEvent& e) {
  if(!active) {
    e.ignore();
    return;
    }
  if(!draggingSliderId.empty()) {
    for(const auto& hit : paintedHits) {
      if(hit.kind == modkit::UiNodeKind::Slider && hit.id == draggingSliderId) {
        updateSliderFromX(hit, e.x, false);
        break;
        }
      }
    }
  e.accept();
  }

void ModPanelMenu::mouseUpEvent(MouseEvent& e) {
  if(!active) {
    e.ignore();
    return;
    }
  draggingSliderId.clear();
  e.accept();
  }

void ModPanelMenu::mouseMoveEvent(MouseEvent& e) {
  if(!active) {
    e.ignore();
    return;
    }
  const int hi = hitControlAt(e.x, e.y);
  const std::string nextHover = (hi >= 0) ? paintedHits[size_t(hi)].id : std::string{};
  const std::string nextSub   = (hi >= 0) ? paintedHits[size_t(hi)].subId : std::string{};
  if(nextHover != hoveredControlId || nextSub != hoveredSubId) {
    hoveredControlId = nextHover;
    hoveredSubId     = nextSub;
    if(!hoveredControlId.empty() && editingInputId.empty())
      selectControlById(hoveredControlId);
    update();
    }
  e.accept();
  }

void ModPanelMenu::mouseWheelEvent(MouseEvent& e) {
  if(!active) {
    e.ignore();
    return;
    }
  if(e.delta > 0)
    scrollContent(-1, e.x, e.y);
  else if(e.delta < 0)
    scrollContent(1, e.x, e.y);
  e.accept();
  }

void ModPanelMenu::paintEvent(PaintEvent& e) {
  previewRenderer.reset();
  paintedHits.clear();
  paintedLists.clear();
  if(!active)
    return;

  Painter p(e);
  const float scale   = Gothic::interfaceScale(this);
  const auto& fntNorm = Resources::font(Resources::FontType::Normal, scale);
  const auto& fntHi   = Resources::font(Resources::FontType::Hi,     scale);
  const auto& fntRed  = Resources::font(Resources::FontType::Red,    scale);

  const bool hasBody = !currentSpec.body.empty();
  const int defW = currentSpec.width  > 0 ? currentSpec.width  : (hasBody ? 760 : 700);
  const int defH = currentSpec.height > 0 ? currentSpec.height : (hasBody ? 540 : 440);
  const int panelW = std::min(w() - int(40 * scale), int(float(defW) * scale));
  const int panelH = std::min(h() - int(40 * scale), int(float(defH) * scale));
  const int px     = (w() - panelW) / 2;
  const int py     = (h() - panelH) / 2;
  const int pad    = int(22 * scale);
  const int lineH  = std::max(int(fntNorm.pixelSize()) + int(10 * scale), int(26 * scale));
  const int ruleH  = std::max(1, int(scale));
  const Brush ruleBrush(Color(0.72f, 0.58f, 0.36f, 0.42f), Painter::Alpha);

  if(backTex != nullptr) {
    p.setBrush(Brush(Color(0.03f, 0.02f, 0.015f, 0.55f), Painter::Alpha));
    p.drawRect(px, py, panelW, panelH);
    p.setBrush(*backTex);
    p.drawRect(px, py, panelW, panelH, 0, 0, backTex->w(), backTex->h());
    } else {
    p.setBrush(Brush(Color(0.06f, 0.05f, 0.04f, 0.94f), Painter::Alpha));
    p.drawRect(px, py, panelW, panelH);
    }

  // Header: title + optional subtitle + owner mod label
  const int titleW = fntHi.textSize(currentSpec.title).w;
  int cursorY = py + pad + int(fntHi.pixelSize());
  fntHi.drawText(p, px + (panelW - titleW) / 2, cursorY, currentSpec.title);

  if(!currentSpec.ownerMod.empty()) {
    const int modW = fntNorm.textSize(currentSpec.ownerMod).w;
    if(px + (panelW + titleW) / 2 + int(12 * scale) < px + panelW - pad - modW)
      fntNorm.drawText(p, px + panelW - pad - modW, cursorY, currentSpec.ownerMod);
    }

  if(!currentSpec.subtitle.empty()) {
    cursorY += lineH - int(4 * scale);
    const int subW = fntNorm.textSize(currentSpec.subtitle).w;
    fntNorm.drawText(p, px + (panelW - subW) / 2, cursorY, currentSpec.subtitle);
    }

  const int headerRuleY = cursorY + int(10 * scale);
  p.setBrush(ruleBrush);
  p.drawRect(px + pad, headerRuleY, panelW - pad * 2, ruleH);

  // Footer: optional bottom action bar + key hint
  const int footerH     = currentSpec.actions.empty() ? lineH : (lineH * 2 + int(8 * scale));
  const int footerRuleY = py + panelH - pad - footerH;
  p.setBrush(ruleBrush);
  p.drawRect(px + pad, footerRuleY, panelW - pad * 2, ruleH);

  const int contentTop = headerRuleY + int(12 * scale);
  const int contentBot = footerRuleY - int(10 * scale);
  const int contentH   = std::max(lineH, contentBot - contentTop);
  const int innerW     = std::max(1, panelW - pad * 2);

  const std::string_view selId = (selectedControl < controlList.size())
      ? std::string_view(controlList[selectedControl].id)
      : std::string_view{};

  if(hasBody) {
    const int bodyH = ModUiRenderer::measureList(currentSpec.body, innerW, scale, false);
    maxBodyScroll = std::max(0, bodyH - contentH);
    bodyScrollPx  = std::clamp(bodyScrollPx, 0, maxBodyScroll);

    const bool caretOn = !editingInputId.empty() && (((caretClockMs / 500u) % 2u) == 0u);
    ModUiRenderer::PaintContext ctx{
      p, scale, slotTex,
      hasItemPreview ? &previewRenderer : nullptr,
      previewSpinDeg,
      &previewDraws,
      &paintedHits,
      &paintedLists,
      &listScrolls,
      selId,
      hoveredControlId,
      hoveredSubId,
      editingInputId,
      draftInputText,
      caretOn,
      false
      };
    ModUiRenderer::paintList(ctx, currentSpec.body, px + pad, contentTop - bodyScrollPx,
                             innerW, contentTop, contentBot);

    if(bodyScrollPx > 0) {
      const int uw = fntHi.textSize("^").w;
      fntHi.drawText(p, px + panelW - pad - uw, contentTop + int(fntHi.pixelSize()), "^");
      }
    if(bodyScrollPx < maxBodyScroll) {
      const int dw = fntHi.textSize("v").w;
      fntHi.drawText(p, px + panelW - pad - dw, contentBot - int(2 * scale), "v");
      }
    } else {
    // Classic v1.0 flat rows
    const size_t maxRows = std::max<size_t>(1, size_t(contentH / lineH));
    if(rowScroll >= currentSpec.rows.size() && !currentSpec.rows.empty())
      rowScroll = currentSpec.rows.size() - 1;
    const int rowTextBaseOff = (lineH + int(fntNorm.pixelSize())) / 2 - int(2 * scale);
    for(size_t i = 0; i < maxRows && (rowScroll + i) < currentSpec.rows.size(); ++i) {
      const auto& row = currentSpec.rows[rowScroll + i];
      const int   ry  = contentTop + int(i) * lineH;
      const auto& rf  = (row.tone == modkit::PanelTone::Accent || row.tone == modkit::PanelTone::Good)
                        ? fntHi
                        : (row.tone == modkit::PanelTone::Warn ? fntRed : fntNorm);
      rf.drawText(p, px + pad + int(6 * scale), ry + rowTextBaseOff, row.label);
      if(!row.value.empty()) {
        const int vw = rf.textSize(row.value).w;
        rf.drawText(p, px + panelW - pad - int(6 * scale) - vw, ry + rowTextBaseOff, row.value);
        }
      }
    }

  // Bottom action bar (if present)
  const int rowTextBaseOff = (lineH + int(fntNorm.pixelSize())) / 2 - int(2 * scale);
  if(!currentSpec.actions.empty()) {
    const int actY   = footerRuleY + int(8 * scale);
    const int gap    = int(12 * scale);
    const int n      = int(currentSpec.actions.size());
    const int btnW   = std::max(int(80 * scale), (innerW - gap * (n - 1)) / std::max(1, n));
    for(int i = 0; i < n; ++i) {
      const auto& act = currentSpec.actions[size_t(i)];
      const int bx  = px + pad + i * (btnW + gap);
      const bool sel = (!selId.empty() && selId == act.id);
      const bool hov = (!hoveredControlId.empty() && hoveredControlId == act.id);
      if(sel && act.enabled) {
        p.setBrush(Brush(Color(0.32f, 0.23f, 0.10f, 0.58f), Painter::Alpha));
        p.drawRect(bx, actY, btnW, lineH);
        p.setBrush(Brush(Color(0.88f, 0.68f, 0.30f, 0.90f), Painter::Alpha));
        p.drawRect(bx, actY, std::max(2, int(3 * scale)), lineH);
        } else if(hov && act.enabled) {
        p.setBrush(Brush(Color(0.24f, 0.19f, 0.13f, 0.50f), Painter::Alpha));
        p.drawRect(bx, actY, btnW, lineH);
        } else {
        p.setBrush(Brush(Color(0.14f, 0.11f, 0.08f, 0.42f), Painter::Alpha));
        p.drawRect(bx, actY, btnW, lineH);
        }
      const auto& bf = !act.enabled ? fntRed : ((sel || hov) ? fntHi : fntNorm);
      const int lw = bf.textSize(act.label).w;
      bf.drawText(p, bx + (btnW - lw) / 2, actY + rowTextBaseOff, act.label);
      ModUiRenderer::ControlHit hit;
      hit.kind    = modkit::UiNodeKind::Button;
      hit.id      = act.id;
      hit.enabled = act.enabled;
      hit.x = bx; hit.y = actY; hit.w = btnW; hit.h = lineH;
      paintedHits.push_back(std::move(hit));
      }
    }

  const std::string hint = !editingInputId.empty()
      ? "Type text   Backspace: Delete   Enter: Apply   Esc: Cancel"
      : (controlList.empty()
             ? "Esc / RClick: Close"
             : "Arrows / Tab: Navigate   Enter / Click: Interact   Esc / RClick: Close");
  const int hintW = fntNorm.textSize(hint).w;
  fntNorm.drawText(p, px + (panelW - hintW) / 2, py + panelH - pad + int(2 * scale), hint);
  }
