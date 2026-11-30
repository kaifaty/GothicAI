#include "modhudoverlay.h"

#include <Tempest/Painter>

#include <algorithm>
#include <sstream>
#include <vector>

#include "gothic.h"
#include "moduirenderer.h"
#include "resources.h"
#include "utils/gthfont.h"
#include "world/world.h"

using namespace Tempest;

ModHudOverlay::ModHudOverlay() {
  setFocusPolicy(NoFocus);
  backTex = Resources::loadTexture("DLG_CHOICE.TGA");
  }

void ModHudOverlay::setWidget(const modkit::HudWidgetSpec& spec) {
  if(spec.id.empty())
    return;
  if(!spec.visible) {
    if(widgets.erase(spec.id) > 0)
      update();
    return;
    }
  const bool exists = widgets.find(spec.id) != widgets.end();
  if(!exists) {
    if(widgets.size() >= modkit::UiLimits::MaxHudTotal)
      return;
    size_t perMod = 0;
    for(const auto& [k, v] : widgets) {
      (void)k;
      if(v.ownerMod == spec.ownerMod)
        ++perMod;
      }
    if(perMod >= modkit::UiLimits::MaxHudPerMod)
      return;
    }
  modkit::HudWidgetSpec clean = spec;
  modkit::sanitizeHudSpec(clean);
  widgets[clean.id] = std::move(clean);
  update();
  }

void ModHudOverlay::removeWidget(std::string_view id) {
  if(widgets.erase(std::string(id)) > 0)
    update();
  }

void ModHudOverlay::clearForMod(std::string_view modId) {
  if(modId.empty()) {
    if(!widgets.empty()) {
      widgets.clear();
      update();
      }
    return;
    }
  bool changed = false;
  for(auto it = widgets.begin(); it != widgets.end(); ) {
    if(it->second.ownerMod == modId) {
      it = widgets.erase(it);
      changed = true;
      } else {
      ++it;
      }
    }
  if(changed)
    update();
  }

void ModHudOverlay::onWorldChanged() {
  if(!widgets.empty()) {
    widgets.clear();
    update();
    }
  }

std::string ModHudOverlay::statusSummary() const {
  std::ostringstream oss;
  oss << "count=" << widgets.size();
  if(!widgets.empty()) {
    oss << " ids=";
    bool first = true;
    for(const auto& [id, spec] : widgets) {
      if(!first)
        oss << ",";
      first = false;
      oss << id << "@" << modkit::hudAnchorName(spec.anchor);
      }
    }
  return oss.str();
  }

void ModHudOverlay::paintEvent(PaintEvent& e) {
  if(widgets.empty() || (suppressedFn && suppressedFn()))
    return;
  auto* world = Gothic::inst().world();
  if(world == nullptr || world->view() == nullptr ||
     Gothic::inst().isHudHidden() || Gothic::inst().isDesktop() ||
     Gothic::inst().checkLoading() != Gothic::LoadState::Idle)
    return;

  Painter p(e);
  const float scale = Gothic::interfaceScale(this);
  const auto& fntHi = Resources::font(Resources::FontType::Hi, scale);
  const int   pad   = int(10 * scale);
  const int   gap   = int(8 * scale);
  const int   ruleH = std::max(1, int(scale));
  const int   marginX = int(14 * scale);

  struct CardBox {
    const modkit::HudWidgetSpec* spec = nullptr;
    int boxW = 0;
    int boxH = 0;
    };

  std::vector<CardBox> groups[8];
  for(const auto& [id, spec] : widgets) {
    (void)id;
    if(!spec.visible)
      continue;
    const int boxW = std::min(w() - marginX * 2, int(float(spec.width) * scale));
    const int innerW = std::max(1, boxW - pad * 2);
    int boxH = pad * 2;
    if(!spec.title.empty()) {
      boxH += int(fntHi.pixelSize()) + int(6 * scale);
      if(!spec.body.empty())
        boxH += int(4 * scale);
      }
    boxH += ModUiRenderer::measureList(spec.body, innerW, scale, true);
    const size_t gi = size_t(spec.anchor);
    if(gi < 8)
      groups[gi].push_back(CardBox{&spec, boxW, boxH});
    }

  for(auto& grp : groups) {
    std::sort(grp.begin(), grp.end(), [](const CardBox& a, const CardBox& b) {
      if(a.spec->order != b.spec->order)
        return a.spec->order < b.spec->order;
      return a.spec->id < b.spec->id;
      });
    }

  auto paintCard = [&](const CardBox& cb, int x, int y) {
    if(backTex != nullptr) {
      p.setBrush(Brush(Color(0.03f, 0.02f, 0.015f, 0.62f), Painter::Alpha));
      p.drawRect(x, y, cb.boxW, cb.boxH);
      p.setBrush(*backTex);
      p.drawRect(x, y, cb.boxW, cb.boxH, 0, 0, backTex->w(), backTex->h());
      p.setBrush(Brush(Color(0.03f, 0.02f, 0.015f, 0.35f), Painter::Alpha));
      p.drawRect(x, y, cb.boxW, cb.boxH);
      } else {
      p.setBrush(Brush(Color(0.05f, 0.04f, 0.03f, 0.86f), Painter::Alpha));
      p.drawRect(x, y, cb.boxW, cb.boxH);
      }
    p.setBrush(Brush(Color(0.76f, 0.60f, 0.32f, 0.52f), Painter::Alpha));
    p.drawRect(x, y, cb.boxW, ruleH);
    p.drawRect(x, y + cb.boxH - ruleH, cb.boxW, ruleH);
    p.drawRect(x, y, ruleH, cb.boxH);
    p.drawRect(x + cb.boxW - ruleH, y, ruleH, cb.boxH);

    int cy = y + pad;
    const int innerX = x + pad;
    const int innerW = std::max(1, cb.boxW - pad * 2);
    if(!cb.spec->title.empty()) {
      const int titleBase = cy + int(fntHi.pixelSize());
      fntHi.drawText(p, innerX, titleBase, cb.spec->title);
      p.setBrush(Brush(Color(0.76f, 0.60f, 0.32f, 0.40f), Painter::Alpha));
      p.drawRect(innerX, titleBase + int(3 * scale), innerW, ruleH);
      cy += int(fntHi.pixelSize()) + int(6 * scale);
      if(!cb.spec->body.empty())
        cy += int(4 * scale);
      }

    ModUiRenderer::PaintContext ctx{
      p, scale, nullptr, nullptr, 0.f, nullptr, nullptr, nullptr, nullptr, {}, {}, {}, {}, {}, false, true
      };
    ModUiRenderer::paintList(ctx, cb.spec->body, innerX, cy, innerW, y, y + cb.boxH);
    };

  // Safe-zone offsets avoid stock FPS (top-left), enemy HP bar (top-center), clock (top-right),
  // hero HP/stamina (bottom-left), swim bar (bottom-center), and mana bar (bottom-right).
  for(size_t gi = 0; gi < 8; ++gi) {
    const auto& grp = groups[gi];
    if(grp.empty())
      continue;
    const auto anchor = modkit::HudAnchor(gi);
    const bool isBottom = (anchor == modkit::HudAnchor::BottomLeft ||
                           anchor == modkit::HudAnchor::BottomCenter ||
                           anchor == modkit::HudAnchor::BottomRight);
    const bool isMiddle = (anchor == modkit::HudAnchor::MiddleLeft ||
                           anchor == modkit::HudAnchor::MiddleRight);
    int totalH = 0;
    for(size_t i = 0; i < grp.size(); ++i) {
      totalH += grp[i].boxH;
      if(i + 1 < grp.size())
        totalH += gap;
      }

    int cy = 0;
    if(anchor == modkit::HudAnchor::TopLeft)
      cy = int(42 * scale);
    else if(anchor == modkit::HudAnchor::TopCenter)
      cy = int(58 * scale);
    else if(anchor == modkit::HudAnchor::TopRight)
      cy = int(38 * scale);
    else if(isMiddle)
      cy = std::max(int(48 * scale), (h() - totalH) / 2);
    else if(anchor == modkit::HudAnchor::BottomCenter)
      cy = h() - int(54 * scale) - totalH;
    else if(isBottom)
      cy = h() - int(74 * scale) - totalH;

    for(const auto& cb : grp) {
      int cx = marginX;
      if(anchor == modkit::HudAnchor::TopCenter || anchor == modkit::HudAnchor::BottomCenter)
        cx = (w() - cb.boxW) / 2;
      else if(anchor == modkit::HudAnchor::TopRight || anchor == modkit::HudAnchor::MiddleRight ||
              anchor == modkit::HudAnchor::BottomRight)
        cx = w() - marginX - cb.boxW;
      paintCard(cb, cx, cy);
      cy += cb.boxH + gap;
      }
    }
  }
