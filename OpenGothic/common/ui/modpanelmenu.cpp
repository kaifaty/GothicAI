#include "modpanelmenu.h"

#include <Tempest/Painter>

#include <algorithm>
#include <cmath>
#include <sstream>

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
  slotTex = Resources::loadTexture("INV_SLOT.TGA");
  }

void ModPanelMenu::rebuildActionList(bool preserveSelection) {
  const std::string prevId = (preserveSelection && selectedAction < actionList.size())
      ? actionList[selectedAction].id
      : std::string{};

  actionList.clear();
  if(!currentSpec.body.empty()) {
    std::vector<std::pair<std::string, bool>> inlineBtns;
    ModUiRenderer::collectButtons(currentSpec.body, inlineBtns);
    for(const auto& [id, en] : inlineBtns)
      actionList.push_back(ActionEntry{id, en});
    }
  for(const auto& act : currentSpec.actions) {
    bool duplicate = false;
    for(const auto& existing : actionList) {
      if(existing.id == act.id) {
        duplicate = true;
        break;
        }
      }
    if(!duplicate)
      actionList.push_back(ActionEntry{act.id, act.enabled});
    }

  selectedAction = 0;
  if(!prevId.empty()) {
    for(size_t i = 0; i < actionList.size(); ++i) {
      if(actionList[i].id == prevId && actionList[i].enabled) {
        selectedAction = i;
        return;
        }
      }
    }
  for(size_t i = 0; i < actionList.size(); ++i) {
    if(actionList[i].enabled) {
      selectedAction = i;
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
    hoveredButtonId.clear();
    previewRenderer.reset();
    }
  rebuildActionList(samePanel);
  active = !currentSpec.title.empty();
  update();
  }

void ModPanelMenu::close() {
  if(!active)
    return;
  active          = false;
  hasItemPreview  = false;
  currentSpec     = {};
  actionList.clear();
  paintedHits.clear();
  selectedAction  = 0;
  hoveredButtonId.clear();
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
  if(hasItemPreview && dt > 0) {
    previewSpinDeg = std::fmod(previewSpinDeg + float(dt) * 0.030f, 360.f);
    update();
    }
  }

void ModPanelMenu::draw(Encoder<CommandBuffer>& cmd) {
  if(!active || !hasItemPreview)
    return;
  previewRenderer.draw(cmd);
  }

bool ModPanelMenu::benchTriggerAction(std::string_view actionId) {
  if(!active)
    return false;
  for(size_t i = 0; i < actionList.size(); ++i) {
    if(actionList[i].id == actionId) {
      if(!actionList[i].enabled)
        return false;
      selectedAction = i;
      triggerActionById(actionList[i].id, actionList[i].enabled);
      return true;
      }
    }
  return false;
  }

std::string ModPanelMenu::statusSummary() const {
  std::ostringstream oss;
  oss << "active=" << (active ? 1 : 0)
      << " id=" << (currentSpec.id.empty() ? "none" : currentSpec.id)
      << " nodes=" << modkit::countUiNodes(currentSpec.body)
      << " actions=" << actionList.size()
      << " preview_draws=" << previewDraws;
  return oss.str();
  }

void ModPanelMenu::moveAction(int delta) {
  if(actionList.empty())
    return;
  const size_t n = actionList.size();
  if(delta < 0)
    selectedAction = (selectedAction == 0) ? (n - 1) : (selectedAction - 1);
  else if(delta > 0)
    selectedAction = (selectedAction + 1) % n;
  Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_BROWSE"));
  update();
  }

void ModPanelMenu::scrollContent(int delta) {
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
  if(mh != nullptr && world != nullptr) {
    modkit::RealWorldAdapter adapter(*world);
    mh->dispatchPanelAction(adapter, panelId, actId);
    } else if(actId == "close") {
    close();
    }
  update();
  }

void ModPanelMenu::triggerSelectedAction() {
  if(!active)
    return;
  if(actionList.empty()) {
    close();
    return;
    }
  if(selectedAction >= actionList.size())
    return;
  const auto act = actionList[selectedAction];
  triggerActionById(act.id, act.enabled);
  }

void ModPanelMenu::keyDownEvent(KeyEvent& e) {
  if(!active) {
    e.ignore();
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
    if(!currentSpec.body.empty() && maxBodyScroll > 0)
      scrollContent(-1);
    else if(!actionList.empty() && currentSpec.rows.size() <= 8)
      moveAction(-1);
    else
      scrollContent(-1);
    e.accept();
    return;
    }
  if(e.key == Event::K_Down || act == KeyCodec::Back) {
    if(!currentSpec.body.empty() && maxBodyScroll > 0)
      scrollContent(1);
    else if(!actionList.empty() && currentSpec.rows.size() <= 8)
      moveAction(1);
    else
      scrollContent(1);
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
    scrollContent(-1);
  else if(e.key == Event::K_Down || act == KeyCodec::Back)
    scrollContent(1);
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

int ModPanelMenu::hitButtonAt(int mx, int my) const {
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
    Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_ESC"));
    close();
    e.accept();
    return;
    }
  if(e.button == Event::ButtonLeft) {
    const int hi = hitButtonAt(e.x, e.y);
    if(hi >= 0) {
      const auto hit = paintedHits[size_t(hi)];
      for(size_t i = 0; i < actionList.size(); ++i) {
        if(actionList[i].id == hit.id) {
          selectedAction = i;
          break;
          }
        }
      triggerActionById(hit.id, hit.enabled);
      }
    }
  e.accept();
  }

void ModPanelMenu::mouseMoveEvent(MouseEvent& e) {
  if(!active) {
    e.ignore();
    return;
    }
  const int hi = hitButtonAt(e.x, e.y);
  const std::string nextHover = (hi >= 0) ? paintedHits[size_t(hi)].id : std::string{};
  if(nextHover != hoveredButtonId) {
    hoveredButtonId = nextHover;
    if(!hoveredButtonId.empty()) {
      for(size_t i = 0; i < actionList.size(); ++i) {
        if(actionList[i].id == hoveredButtonId) {
          selectedAction = i;
          break;
          }
        }
      }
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
    scrollContent(-1);
  else if(e.delta < 0)
    scrollContent(1);
  e.accept();
  }

void ModPanelMenu::paintEvent(PaintEvent& e) {
  previewRenderer.reset();
  paintedHits.clear();
  if(!active)
    return;

  Painter p(e);
  const float scale   = Gothic::interfaceScale(this);
  const auto& fntNorm = Resources::font(Resources::FontType::Normal, scale);
  const auto& fntHi   = Resources::font(Resources::FontType::Hi,     scale);
  const auto& fntRed  = Resources::font(Resources::FontType::Red,    scale);

  const bool hasBody = !currentSpec.body.empty();
  const int defW = currentSpec.width  > 0 ? currentSpec.width  : (hasBody ? 760 : 700);
  const int defH = currentSpec.height > 0 ? currentSpec.height : (hasBody ? 500 : 440);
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

  const std::string_view selId = (selectedAction < actionList.size())
      ? std::string_view(actionList[selectedAction].id)
      : std::string_view{};

  if(hasBody) {
    const int bodyH = ModUiRenderer::measureList(currentSpec.body, innerW, scale, false);
    maxBodyScroll = std::max(0, bodyH - contentH);
    bodyScrollPx  = std::clamp(bodyScrollPx, 0, maxBodyScroll);

    ModUiRenderer::PaintContext ctx{
      p, scale, slotTex,
      hasItemPreview ? &previewRenderer : nullptr,
      previewSpinDeg,
      &previewDraws,
      &paintedHits,
      selId,
      hoveredButtonId,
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
      const bool hov = (!hoveredButtonId.empty() && hoveredButtonId == act.id);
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
      paintedHits.push_back(ModUiRenderer::ButtonHit{act.id, act.enabled, bx, actY, btnW, lineH});
      }
    }

  const std::string hint = actionList.empty()
      ? "Esc / RClick: Close"
      : "Arrows: Select   Enter / Click: Confirm   Esc / RClick: Close";
  const int hintW = fntNorm.textSize(hint).w;
  fntNorm.drawText(p, px + (panelW - hintW) / 2, py + panelH - pad + int(2 * scale), hint);
  }
