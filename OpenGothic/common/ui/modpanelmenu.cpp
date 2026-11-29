#include "modpanelmenu.h"

#include <Tempest/Painter>

#include <algorithm>

#include "gothic.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"
#include "resources.h"
#include "utils/gthfont.h"
#include "utils/keycodec.h"
#include "world/world.h"

using namespace Tempest;

ModPanelMenu::ModPanelMenu(const KeyCodec& key)
  : keycodec(key) {
  setFocusPolicy(NoFocus);
  backTex = Resources::loadTexture("DLG_CHOICE.TGA");
  }

void ModPanelMenu::show(const modkit::PanelSpec& spec) {
  const bool samePanel = active && currentSpec.id == spec.id;
  currentSpec = spec;
  if(!samePanel) {
    selectedAction = 0;
    for(size_t i = 0; i < currentSpec.actions.size(); ++i) {
      if(currentSpec.actions[i].enabled) {
        selectedAction = i;
        break;
        }
      }
    rowScroll = 0;
    } else {
    if(selectedAction >= currentSpec.actions.size())
      selectedAction = currentSpec.actions.empty() ? 0 : currentSpec.actions.size() - 1;
    if(!currentSpec.actions.empty() && !currentSpec.actions[selectedAction].enabled) {
      for(size_t i = 0; i < currentSpec.actions.size(); ++i) {
        if(currentSpec.actions[i].enabled) {
          selectedAction = i;
          break;
          }
        }
      }
    }
  active = !currentSpec.title.empty();
  update();
  }

void ModPanelMenu::close() {
  if(!active)
    return;
  active = false;
  currentSpec = {};
  selectedAction = 0;
  rowScroll      = 0;
  update();
  }

void ModPanelMenu::tick(uint64_t /*dt*/) {
  if(!active)
    return;
  if(Gothic::inst().world() == nullptr)
    close();
  }

void ModPanelMenu::moveAction(int delta) {
  if(currentSpec.actions.empty())
    return;
  const size_t n = currentSpec.actions.size();
  if(delta < 0)
    selectedAction = (selectedAction == 0) ? (n - 1) : (selectedAction - 1);
  else if(delta > 0)
    selectedAction = (selectedAction + 1) % n;
  update();
  }

void ModPanelMenu::scrollRows(int delta) {
  if(currentSpec.rows.empty())
    return;
  if(delta < 0 && rowScroll > 0)
    --rowScroll;
  else if(delta > 0 && rowScroll + 1 < currentSpec.rows.size())
    ++rowScroll;
  update();
  }

void ModPanelMenu::triggerSelectedAction() {
  if(!active)
    return;
  if(currentSpec.actions.empty()) {
    close();
    return;
    }
  if(selectedAction >= currentSpec.actions.size())
    return;
  const auto& act = currentSpec.actions[selectedAction];
  if(!act.enabled)
    return;
  auto* world = Gothic::inst().world();
  auto* mh    = world ? world->modHost() : nullptr;
  const std::string panelId  = currentSpec.id;
  const std::string actionId = act.id;
  if(mh != nullptr && world != nullptr) {
    modkit::RealWorldAdapter adapter(*world);
    mh->dispatchPanelAction(adapter, panelId, actionId);
    } else if(actionId == "close") {
    close();
    }
  update();
  }

void ModPanelMenu::keyDownEvent(KeyEvent& e) {
  if(!active) {
    e.ignore();
    return;
    }
  const auto act = keycodec.tr(e);
  if(e.key == Event::K_ESCAPE || act == KeyCodec::Escape || act == KeyCodec::Inventory) {
    close();
    e.accept();
    return;
    }
  if(e.key == Event::K_Left || act == KeyCodec::Left || act == KeyCodec::RotateL) {
    moveAction(-1);
    e.accept();
    return;
    }
  if(e.key == Event::K_Right || act == KeyCodec::Right || act == KeyCodec::RotateR) {
    moveAction(1);
    e.accept();
    return;
    }
  if(e.key == Event::K_Up || act == KeyCodec::Forward) {
    if(!currentSpec.actions.empty() && currentSpec.rows.size() <= 8)
      moveAction(-1);
    else
      scrollRows(-1);
    e.accept();
    return;
    }
  if(e.key == Event::K_Down || act == KeyCodec::Back) {
    if(!currentSpec.actions.empty() && currentSpec.rows.size() <= 8)
      moveAction(1);
    else
      scrollRows(1);
    e.accept();
    return;
    }
  if(e.key == Event::K_Return || act == KeyCodec::ActionGeneric) {
    triggerSelectedAction();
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
  const auto act = keycodec.tr(e);
  if(e.key == Event::K_Up || act == KeyCodec::Forward)
    scrollRows(-1);
  else if(e.key == Event::K_Down || act == KeyCodec::Back)
    scrollRows(1);
  else if(e.key == Event::K_Left || act == KeyCodec::Left)
    moveAction(-1);
  else if(e.key == Event::K_Right || act == KeyCodec::Right)
    moveAction(1);
  e.accept();
  }

void ModPanelMenu::keyUpEvent(KeyEvent& e) {
  if(active)
    e.accept();
  }

int ModPanelMenu::actionAtPoint(int mx, int my) const {
  if(!active || currentSpec.actions.empty())
    return -1;
  const float scale = Gothic::interfaceScale(this);
  const auto& fntNorm = Resources::font(Resources::FontType::Normal, scale);
  const int panelW = std::min(w() - int(40*scale), int(700*scale));
  const int panelH = std::min(h() - int(40*scale), int(440*scale));
  const int px     = (w() - panelW) / 2;
  const int py     = (h() - panelH) / 2;
  const int pad    = int(24*scale);
  const int lineH  = std::max(int(fntNorm.pixelSize()) + int(10*scale), int(26*scale));
  const int footerH     = lineH * 2 + int(8*scale);
  const int footerRuleY = py + panelH - pad - footerH;
  const int actY        = footerRuleY + int(8*scale);
  if(my < actY || my > actY + lineH)
    return -1;
  const int totalW = panelW - pad*2;
  const int gap    = int(12*scale);
  const int n      = int(currentSpec.actions.size());
  const int btnW   = std::max(int(80*scale), (totalW - gap * (n - 1)) / std::max(1, n));
  for(int i = 0; i < n; ++i) {
    const int bx = px + pad + i * (btnW + gap);
    if(mx >= bx && mx <= bx + btnW)
      return i;
    }
  return -1;
  }

void ModPanelMenu::mouseDownEvent(MouseEvent& e) {
  if(!active) {
    e.ignore();
    return;
    }
  if(e.button == Event::ButtonLeft) {
    const int idx = actionAtPoint(e.x, e.y);
    if(idx >= 0) {
      selectedAction = size_t(idx);
      triggerSelectedAction();
      }
    }
  e.accept();
  }

void ModPanelMenu::mouseMoveEvent(MouseEvent& e) {
  if(!active) {
    e.ignore();
    return;
    }
  const int idx = actionAtPoint(e.x, e.y);
  if(idx >= 0 && size_t(idx) != selectedAction) {
    selectedAction = size_t(idx);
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
    scrollRows(-1);
  else if(e.delta < 0)
    scrollRows(1);
  e.accept();
  }

void ModPanelMenu::paintEvent(PaintEvent& e) {
  if(!active)
    return;

  Painter p(e);
  const float scale = Gothic::interfaceScale(this);
  const auto& fntNorm = Resources::font(Resources::FontType::Normal, scale);
  const auto& fntHi   = Resources::font(Resources::FontType::Hi,     scale);
  const auto& fntRed  = Resources::font(Resources::FontType::Red,    scale);

  const int panelW = std::min(w() - int(40*scale), int(700*scale));
  const int panelH = std::min(h() - int(40*scale), int(440*scale));
  const int px     = (w() - panelW) / 2;
  const int py     = (h() - panelH) / 2;
  const int pad    = int(24*scale);
  const int lineH  = std::max(int(fntNorm.pixelSize()) + int(10*scale), int(26*scale));
  const int ruleH  = std::max(1, int(scale));
  const Brush ruleBrush(Color(0.72f, 0.58f, 0.36f, 0.40f), Painter::Alpha);

  if(backTex != nullptr) {
    p.setBrush(Brush(Color(0.03f, 0.02f, 0.015f, 0.50f), Painter::Alpha));
    p.drawRect(px, py, panelW, panelH);
    p.setBrush(*backTex);
    p.drawRect(px, py, panelW, panelH, 0, 0, backTex->w(), backTex->h());
    } else {
    p.setBrush(Brush(Color(0.06f, 0.05f, 0.04f, 0.92f), Painter::Alpha));
    p.drawRect(px, py, panelW, panelH);
    }

  // Title & optional subtitle
  const int titleW = fntHi.textSize(currentSpec.title).w;
  int cursorY = py + pad + int(fntHi.pixelSize());
  fntHi.drawText(p, px + (panelW - titleW) / 2, cursorY, currentSpec.title);

  if(!currentSpec.subtitle.empty()) {
    cursorY += lineH - int(4*scale);
    const int subW = fntNorm.textSize(currentSpec.subtitle).w;
    fntNorm.drawText(p, px + (panelW - subW) / 2, cursorY, currentSpec.subtitle);
    }

  const int headerRuleY = cursorY + int(10*scale);
  p.setBrush(ruleBrush);
  p.drawRect(px + pad, headerRuleY, panelW - pad*2, ruleH);

  // Footer: action buttons + hint
  const int footerH     = currentSpec.actions.empty() ? lineH : (lineH * 2 + int(8*scale));
  const int footerRuleY = py + panelH - pad - footerH;
  p.setBrush(ruleBrush);
  p.drawRect(px + pad, footerRuleY, panelW - pad*2, ruleH);

  // Content rows
  const int contentTop = headerRuleY + int(12*scale);
  const int contentH   = std::max(lineH, footerRuleY - contentTop - int(10*scale));
  const size_t maxRows = std::max<size_t>(1, size_t(contentH / lineH));
  if(rowScroll >= currentSpec.rows.size() && !currentSpec.rows.empty())
    rowScroll = currentSpec.rows.size() - 1;

  const int rowTextBaseOff = (lineH + int(fntNorm.pixelSize())) / 2 - int(2*scale);
  for(size_t i = 0; i < maxRows && (rowScroll + i) < currentSpec.rows.size(); ++i) {
    const auto& row = currentSpec.rows[rowScroll + i];
    const int   ry  = contentTop + int(i) * lineH;
    const auto& rf  = (row.tone == modkit::PanelTone::Accent || row.tone == modkit::PanelTone::Good)
                      ? fntHi
                      : (row.tone == modkit::PanelTone::Warn ? fntRed : fntNorm);
    rf.drawText(p, px + pad + int(6*scale), ry + rowTextBaseOff, row.label);
    if(!row.value.empty()) {
      const int vw = rf.textSize(row.value).w;
      rf.drawText(p, px + panelW - pad - int(6*scale) - vw, ry + rowTextBaseOff, row.value);
      }
    }

  // Action bar
  if(!currentSpec.actions.empty()) {
    const int actY = footerRuleY + int(8*scale);
    const int totalW = panelW - pad*2;
    const int gap = int(12*scale);
    const int n = int(currentSpec.actions.size());
    const int btnW = std::max(int(80*scale), (totalW - gap * (n - 1)) / std::max(1, n));
    for(int i = 0; i < n; ++i) {
      const auto& act = currentSpec.actions[size_t(i)];
      const int bx = px + pad + i * (btnW + gap);
      const bool sel = (size_t(i) == selectedAction);
      if(sel) {
        p.setBrush(Brush(Color(0.32f, 0.23f, 0.10f, 0.55f), Painter::Alpha));
        p.drawRect(bx, actY, btnW, lineH);
        p.setBrush(Brush(Color(0.88f, 0.68f, 0.30f, 0.90f), Painter::Alpha));
        p.drawRect(bx, actY, std::max(2, int(3*scale)), lineH);
        } else {
        p.setBrush(Brush(Color(0.14f, 0.11f, 0.08f, 0.40f), Painter::Alpha));
        p.drawRect(bx, actY, btnW, lineH);
        }
      const auto& bf = !act.enabled ? fntRed : (sel ? fntHi : fntNorm);
      const int lw = bf.textSize(act.label).w;
      bf.drawText(p, bx + (btnW - lw) / 2, actY + rowTextBaseOff, act.label);
      }
    }

  const std::string hint = currentSpec.actions.empty()
      ? "Esc: Close"
      : "Arrows: Select   Enter: Confirm   Esc: Close";
  const int hintW = fntNorm.textSize(hint).w;
  fntNorm.drawText(p, px + (panelW - hintW) / 2, py + panelH - pad + int(2*scale), hint);
  }
