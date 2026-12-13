#include "moduirenderer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "game/gamehost.h"
#include "graphics/inventoryrenderer.h"
#include "modkit/contentregistry.h"
#include "resources.h"
#include "utils/gthfont.h"
#include "world/objects/item.h"
#include "world/world.h"

using namespace Tempest;

namespace {

const GthFont& toneFont(modkit::PanelTone tone, const GthFont& fNorm,
                        const GthFont& fHi, const GthFont& fRed) {
  switch(tone) {
    case modkit::PanelTone::Accent:
    case modkit::PanelTone::Good:
      return fHi;
    case modkit::PanelTone::Warn:
      return fRed;
    case modkit::PanelTone::Normal:
    case modkit::PanelTone::Muted:
      return fNorm;
    }
  return fNorm;
  }

std::string formatSliderValue(float v, std::string_view unit) {
  char buf[64] = {};
  const float rounded = std::round(v);
  if(std::fabs(v - rounded) < 1e-3f)
    std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(rounded));
  else
    std::snprintf(buf, sizeof(buf), "%.1f", double(v));
  std::string s(buf);
  if(!unit.empty())
    s.append(unit);
  return s;
  }

int spx(int32_t v, float scale) {
  return int(float(v) * scale);
  }

int baseLineH(const GthFont& fnt, float scale, bool compact) {
  return std::max(int(fnt.pixelSize()) + int((compact ? 6 : 8) * scale),
                  int((compact ? 20 : 24) * scale));
  }

int defaultGapPx(const modkit::UiThemeDef* theme, float scale, bool compact) {
  if(theme != nullptr && theme->gap >= 0 && !compact)
    return spx(theme->gap, scale);
  return int((compact ? 6 : 8) * scale);
  }

std::vector<int> computeHStackWidths(const std::vector<modkit::UiNode>& children,
                                     int innerW, int gap, float scale) {
  const size_t n = children.size();
  std::vector<int> widths(n, 0);
  if(n == 0)
    return widths;
  const int totalGap = gap * int(n > 1 ? n - 1 : 0);
  const int usableW  = std::max(0, innerW - totalGap);

  int   fixedUsed = 0;
  float flexSum   = 0.f;
  std::vector<bool> isFixed(n, false);
  for(size_t i = 0; i < n; ++i) {
    const auto& ch = children[i];
    int fixedW = 0;
    if(ch.kind == modkit::UiNodeKind::ItemPreview) {
      fixedW = spx(ch.size > 0 ? ch.size : (ch.width > 0 ? ch.width : 118), scale);
      } else if(ch.kind == modkit::UiNodeKind::Image && ch.width > 0) {
      fixedW = spx(ch.width, scale);
      } else if(ch.kind == modkit::UiNodeKind::Spacer) {
      fixedW = spx(ch.size > 0 ? ch.size : (ch.width > 0 ? ch.width : 8), scale);
      }
    if(fixedW > 0 && n > 1) {
      fixedW = std::min(fixedW, std::max(int(64 * scale), usableW * 45 / 100));
      widths[i]  = fixedW;
      isFixed[i] = true;
      fixedUsed += fixedW;
      } else {
      flexSum += std::max(0.1f, ch.flex);
      }
    }

  if(fixedUsed > usableW && fixedUsed > 0) {
    const float shrink = float(usableW) / float(fixedUsed);
    fixedUsed = 0;
    for(size_t i = 0; i < n; ++i) {
      if(isFixed[i]) {
        widths[i] = std::max(1, int(std::floor(float(widths[i]) * shrink)));
        fixedUsed += widths[i];
        }
      }
    }

  const int remW = std::max(0, usableW - fixedUsed);
  int assigned = 0;
  size_t lastFlex = n;
  for(size_t i = 0; i < n; ++i) {
    if(!isFixed[i]) {
      lastFlex = i;
      const int cw = (flexSum > 0.f)
          ? int(std::floor(float(remW) * (std::max(0.1f, children[i].flex) / flexSum)))
          : 0;
      widths[i] = std::max(1, cw);
      assigned += widths[i];
      }
    }
  if(lastFlex < n && remW > assigned)
    widths[lastFlex] += (remW - assigned);
  return widths;
  }

void drawFrame(Painter& p, int x, int y, int w, int h, int ruleH, const Color& col) {
  p.setBrush(Brush(col, Painter::Alpha));
  p.drawRect(x, y, w, ruleH);
  p.drawRect(x, y + h - ruleH, w, ruleH);
  p.drawRect(x, y, ruleH, h);
  p.drawRect(x + w - ruleH, y, ruleH, h);
  }

} // namespace

bool ModUiRenderer::containsItemPreview(const std::vector<modkit::UiNode>& nodes) noexcept {
  for(const auto& n : nodes) {
    if(n.kind == modkit::UiNodeKind::ItemPreview ||
       (n.kind == modkit::UiNodeKind::ItemGrid && n.show3dPreview))
      return true;
    if(containsItemPreview(n.children))
      return true;
    }
  return false;
  }

void ModUiRenderer::collectControls(const std::vector<modkit::UiNode>& nodes,
                                    std::vector<std::pair<std::string, bool>>& out) {
  collectControls(nodes, out, nullptr);
  }

void ModUiRenderer::collectControls(const std::vector<modkit::UiNode>& nodes,
                                    std::vector<std::pair<std::string, bool>>& out,
                                    const PaintContext* visibilityCtx) {
  for(const auto& n : nodes) {
    if(visibilityCtx != nullptr && !evaluateVisibleWhen(*visibilityCtx, n))
      continue;
    if(modkit::isInteractiveUiNode(n.kind) && !n.id.empty()) {
      const bool en = n.enabled && ((n.flags & modkit::UiNodeFlag::Disabled) == 0);
      out.emplace_back(n.id, en);
      }
    if(!n.children.empty())
      collectControls(n.children, out, visibilityCtx);
    }
  }

const modkit::UiNode* ModUiRenderer::findNodeById(const std::vector<modkit::UiNode>& nodes,
                                                  std::string_view id) noexcept {
  for(const auto& n : nodes) {
    if(!n.id.empty() && n.id == id)
      return &n;
    if(!n.children.empty()) {
      if(const auto* found = findNodeById(n.children, id))
        return found;
      }
    }
  return nullptr;
  }

int ModUiRenderer::measureList(const std::vector<modkit::UiNode>& nodes, int availW,
                               float scale, bool compact, int defaultGap) {
  return measureList(nodes, availW, scale, compact, defaultGap, nullptr, nullptr, "default");
  }

int ModUiRenderer::measureNode(const modkit::UiNode& node, int availW,
                               float scale, bool compact) {
  return measureNode(node, availW, scale, compact, nullptr, nullptr, "default");
  }

int ModUiRenderer::measureList(const std::vector<modkit::UiNode>& nodes, int availW,
                               float scale, bool compact, int defaultGap,
                               const modkit::UiThemeDef* theme,
                               const modkit::ContentRegistry* registry,
                               std::string_view locale) {
  if(nodes.empty())
    return 0;
  const int gap = (defaultGap >= 0) ? defaultGap : defaultGapPx(theme, scale, compact);
  int total = 0;
  for(size_t i = 0; i < nodes.size(); ++i) {
    total += measureNode(nodes[i], availW, scale, compact, theme, registry, locale);
    if(i + 1 < nodes.size())
      total += gap;
    }
  return total;
  }

int ModUiRenderer::measureNode(const modkit::UiNode& node, int availW,
                               float scale, bool compact,
                               const modkit::UiThemeDef* theme,
                               const modkit::ContentRegistry* registry,
                               std::string_view locale) {
  const auto& fNorm = resolveFont(theme, node.font, int(Resources::FontType::Normal), scale);
  const auto& fHi   = resolveFont(theme, node.font, int(Resources::FontType::Hi),     scale);
  const auto& fRed  = resolveFont(theme, node.font, int(Resources::FontType::Red),    scale);
  const int   lineH = baseLineH(fNorm, scale, compact);
  const int   dGap  = defaultGapPx(theme, scale, compact);

  switch(node.kind) {
    case modkit::UiNodeKind::VStack: {
      const int pad = (node.pad >= 0) ? spx(node.pad, scale) : 0;
      const int gap = (node.gap >= 0) ? spx(node.gap, scale) : dGap;
      const int innerW = std::max(1, availW - pad * 2);
      return pad * 2 + measureList(node.children, innerW, scale, compact, gap, theme, registry, locale);
      }
    case modkit::UiNodeKind::HStack: {
      const int pad = (node.pad >= 0) ? spx(node.pad, scale) : 0;
      const int gap = (node.gap >= 0) ? spx(node.gap, scale) : int((compact ? 6 : 10) * scale);
      const int innerW = std::max(1, availW - pad * 2);
      const auto colW  = computeHStackWidths(node.children, innerW, gap, scale);
      int maxH = 0;
      for(size_t i = 0; i < node.children.size(); ++i)
        maxH = std::max(maxH, measureNode(node.children[i], colW[i], scale, compact, theme, registry, locale));
      return pad * 2 + maxH;
      }
    case modkit::UiNodeKind::Card: {
      const int defPad = (theme != nullptr && theme->padding >= 0 && !compact)
          ? spx(theme->padding, scale)
          : int((compact ? 8 : 10) * scale);
      const int pad = (node.pad >= 0) ? spx(node.pad, scale) : defPad;
      const int gap = (node.gap >= 0) ? spx(node.gap, scale) : dGap;
      const int innerW = std::max(1, availW - pad * 2);
      int h = pad * 2;
      if(!node.title.empty()) {
        h += int(fHi.pixelSize()) + int(6 * scale);
        if(!node.children.empty())
          h += int(4 * scale);
        }
      h += measureList(node.children, innerW, scale, compact, gap, theme, registry, locale);
      return h;
      }
    case modkit::UiNodeKind::Text: {
      const auto& fnt = toneFont(node.tone, fNorm, fHi, fRed);
      const std::string txt = resolveLocalizedText(node.text, registry, locale);
      if(txt.empty())
        return int(fnt.pixelSize());
      if(node.wrap && availW > 0) {
        const auto sz = fnt.textSize(availW, txt);
        return std::max(int(fnt.pixelSize()), sz.h) + int(2 * scale);
        }
      return int(fnt.pixelSize()) + int(4 * scale);
      }
    case modkit::UiNodeKind::KeyValue:
      return lineH;
    case modkit::UiNodeKind::Bar: {
      const int trackH = (node.height > 0)
          ? std::max(int(8 * scale), spx(node.height, scale))
          : int((compact ? 11 : 14) * scale);
      const bool hasHeader = !node.label.empty() || !node.text.empty();
      const int headerH = hasHeader ? (int(fNorm.pixelSize()) + int(4 * scale)) : 0;
      return headerH + trackH + int(2 * scale);
      }
    case modkit::UiNodeKind::Badge:
      return int(fHi.pixelSize()) + int((compact ? 8 : 10) * scale);
    case modkit::UiNodeKind::Button:
      return std::max(int(fNorm.pixelSize()) + int(10 * scale), int(28 * scale));
    case modkit::UiNodeKind::ItemPreview: {
      const int pref = spx(node.size > 0 ? node.size : (node.width > 0 ? node.width : 118), scale);
      return std::max(int(56 * scale), std::min(availW, pref));
      }
    case modkit::UiNodeKind::Image: {
      if(node.height > 0)
        return spx(node.height, scale);
      if(const auto* tex = Resources::loadTexture(node.texture)) {
        const int tw = std::max(1, tex->w());
        const int th = std::max(1, tex->h());
        const int dw = (node.width > 0) ? std::min(availW, spx(node.width, scale))
                                        : std::min(availW, spx(tw, scale));
        return std::max(int(16 * scale), int(int64_t(th) * dw / tw));
        }
      return int(40 * scale);
      }
    case modkit::UiNodeKind::Divider:
      return std::max(int(6 * scale), int(8 * scale));
    case modkit::UiNodeKind::Spacer:
      return std::max(1, spx(node.size > 0 ? node.size : (node.height > 0 ? node.height : 8), scale));
    case modkit::UiNodeKind::Tabs:
      return std::max(int(fHi.pixelSize()) + int(14 * scale), int(30 * scale));
    case modkit::UiNodeKind::List: {
      const int rowH  = std::max(int(fNorm.pixelSize()) + int(8 * scale), int(24 * scale));
      const int rows  = std::max(1, std::min(int(node.maxVisible), std::max(1, int(node.options.size()))));
      const int pad   = int(4 * scale);
      return pad * 2 + rows * rowH;
      }
    case modkit::UiNodeKind::Toggle:
      return std::max(int(fNorm.pixelSize()) + int(10 * scale), int(28 * scale));
    case modkit::UiNodeKind::Slider: {
      const int headerH = int(fNorm.pixelSize()) + int(5 * scale);
      const int trackH  = int(18 * scale);
      return headerH + trackH + int(2 * scale);
      }
    case modkit::UiNodeKind::Input: {
      const int boxH   = std::max(int(fNorm.pixelSize()) + int(10 * scale), int(28 * scale));
      const int lblH   = node.label.empty() ? 0 : (int(fNorm.pixelSize()) + int(4 * scale));
      return lblH + boxH;
      }
    case modkit::UiNodeKind::ItemGrid:
    case modkit::UiNodeKind::SaveSlotList:
    case modkit::UiNodeKind::DocumentView:
    case modkit::UiNodeKind::DialogChoices:
    case modkit::UiNodeKind::KeyBind:
    case modkit::UiNodeKind::ChoiceBox:
      return measureSystemNode(node, availW, scale, compact, theme, registry, locale);
    }
  return lineH;
  }

void ModUiRenderer::paintList(PaintContext& ctx, const std::vector<modkit::UiNode>& nodes,
                              int x, int y, int w, int clipTop, int clipBottom, int defaultGap) {
  if(nodes.empty())
    return;
  const int gap = (defaultGap >= 0) ? defaultGap : defaultGapPx(ctx.theme, ctx.scale, ctx.compact);
  int cy = y;
  bool anyPrev = false;
  for(size_t i = 0; i < nodes.size(); ++i) {
    if(!evaluateVisibleWhen(ctx, nodes[i]))
      continue;
    if(anyPrev)
      cy += gap;
    const int ch = measureNode(nodes[i], w, ctx.scale, ctx.compact, ctx.theme, ctx.registry, ctx.locale);
    paintNode(ctx, nodes[i], x, cy, w, ch, clipTop, clipBottom);
    cy += ch;
    anyPrev = true;
    }
  }

void ModUiRenderer::paintNode(PaintContext& ctx, const modkit::UiNode& node,
                              int x, int y, int w, int h, int clipTop, int clipBottom) {
  if(y + h <= clipTop || y >= clipBottom)
    return;
  if(!evaluateVisibleWhen(ctx, node))
    return;

  // Two-pass DrawPass::Front only draws ItemGrid overlays and traverses containers.
  if(ctx.drawPass == DrawPass::Front &&
     node.kind != modkit::UiNodeKind::VStack &&
     node.kind != modkit::UiNodeKind::HStack &&
     node.kind != modkit::UiNodeKind::Card &&
     node.kind != modkit::UiNodeKind::ItemGrid)
    return;

  Painter&    p     = ctx.painter;
  const float scale = ctx.scale;
  const auto& fNorm = resolveFont(ctx.theme, node.font, int(Resources::FontType::Normal), scale);
  const auto& fHi   = resolveFont(ctx.theme, node.font, int(Resources::FontType::Hi),     scale);
  const auto& fRed  = resolveFont(ctx.theme, node.font, int(Resources::FontType::Red),    scale);
  const auto& fDis  = resolveFont(ctx.theme, node.font, int(Resources::FontType::Disabled), scale);
  const int   ruleH = std::max(1, int(scale));
  const int   dGap  = defaultGapPx(ctx.theme, scale, ctx.compact);
  const bool  isEn  = node.enabled && ((node.flags & modkit::UiNodeFlag::Disabled) == 0);
  const Color accentBase = resolveAccentColor(ctx.theme, node.tone, 0.90f);

  switch(node.kind) {
    case modkit::UiNodeKind::VStack: {
      const int pad = (node.pad >= 0) ? spx(node.pad, scale) : 0;
      const int gap = (node.gap >= 0) ? spx(node.gap, scale) : dGap;
      paintList(ctx, node.children, x + pad, y + pad, std::max(1, w - pad * 2), clipTop, clipBottom, gap);
      break;
      }

    case modkit::UiNodeKind::HStack: {
      const int pad    = (node.pad >= 0) ? spx(node.pad, scale) : 0;
      const int gap    = (node.gap >= 0) ? spx(node.gap, scale) : int((ctx.compact ? 6 : 10) * scale);
      const int innerW = std::max(1, w - pad * 2);
      const auto colW  = computeHStackWidths(node.children, innerW, gap, scale);
      int cx = x + pad;
      for(size_t i = 0; i < node.children.size(); ++i) {
        if(evaluateVisibleWhen(ctx, node.children[i])) {
          const int ch = measureNode(node.children[i], colW[i], scale, ctx.compact,
                                     ctx.theme, ctx.registry, ctx.locale);
          paintNode(ctx, node.children[i], cx, y + pad, colW[i], ch, clipTop, clipBottom);
          }
        cx += colW[i] + gap;
        }
      break;
      }

    case modkit::UiNodeKind::Card: {
      const int defPad = (ctx.theme != nullptr && ctx.theme->padding >= 0 && !ctx.compact)
          ? spx(ctx.theme->padding, scale)
          : int((ctx.compact ? 8 : 10) * scale);
      const int pad = (node.pad >= 0) ? spx(node.pad, scale) : defPad;
      const int gap = (node.gap >= 0) ? spx(node.gap, scale) : dGap;
      const int drawTop = std::max(y, clipTop);
      const int drawBot = std::min(y + h, clipBottom);
      const std::string titleTxt = resolveLocalizedText(node.title, ctx.registry, ctx.locale);
      if(ctx.drawPass != DrawPass::Front && drawBot > drawTop &&
         (node.flags & modkit::UiNodeFlag::Transparent) == 0) {
        const float op = (ctx.theme != nullptr) ? ctx.theme->opacity : 1.f;
        p.setBrush(Brush(Color(0.05f, 0.04f, 0.03f, 0.58f * op), Painter::Alpha));
        p.drawRect(x, drawTop, w, drawBot - drawTop);
        if(y >= clipTop && y + h <= clipBottom)
          drawFrame(p, x, y, w, h, ruleH, resolveAccentColor(ctx.theme, node.tone, 0.42f));
        if(node.tone == modkit::PanelTone::Accent || node.tone == modkit::PanelTone::Good ||
           node.tone == modkit::PanelTone::Warn) {
          p.setBrush(Brush(resolveAccentColor(ctx.theme, node.tone, 0.85f), Painter::Alpha));
          p.drawRect(x, drawTop, std::max(2, int(3 * scale)), drawBot - drawTop);
          }
        }
      int cy = y + pad;
      const int innerX = x + pad;
      const int innerW = std::max(1, w - pad * 2);
      if(!titleTxt.empty()) {
        const int titleBase = cy + int(fHi.pixelSize());
        if(ctx.drawPass != DrawPass::Front && cy >= clipTop && titleBase <= clipBottom) {
          const auto& tf = (node.tone == modkit::PanelTone::Warn) ? fRed : fHi;
          tf.drawText(p, innerX, titleBase, tf.elideText(titleTxt, innerW));
          p.setBrush(Brush(resolveAccentColor(ctx.theme, node.tone, 0.35f), Painter::Alpha));
          p.drawRect(innerX, titleBase + int(4 * scale), innerW, ruleH);
          }
        cy += int(fHi.pixelSize()) + int(6 * scale);
        if(!node.children.empty())
          cy += int(4 * scale);
        }
      paintList(ctx, node.children, innerX, cy, innerW, clipTop, clipBottom, gap);
      break;
      }

    case modkit::UiNodeKind::Text: {
      if(y < clipTop || y + int(fNorm.pixelSize()) > clipBottom)
        break;
      const auto& fnt = !isEn ? fDis : toneFont(node.tone, fNorm, fHi, fRed);
      const std::string txt = resolveNodeText(ctx, node, node.text);
      if(txt.empty())
        break;
      if(node.wrap) {
        const AlignFlag align = (node.align == modkit::UiAlign::Center ||
                                 (node.flags & modkit::UiNodeFlag::Centered) != 0)
            ? AlignHCenter
            : (node.align == modkit::UiAlign::Right ? AlignRight : AlignLeft);
        const int availH = std::max(int(fnt.pixelSize()), std::min(h, clipBottom - y));
        fnt.drawText(p, x, y + int(fnt.pixelSize()), w, availH, txt, align);
        } else {
        const std::string line = fnt.elideText(txt, w);
        const int tw = fnt.textSize(line).w;
        int tx = x;
        if(node.align == modkit::UiAlign::Center || (node.flags & modkit::UiNodeFlag::Centered) != 0)
          tx = x + std::max(0, (w - tw) / 2);
        else if(node.align == modkit::UiAlign::Right)
          tx = x + std::max(0, w - tw);
        fnt.drawText(p, tx, y + int(fnt.pixelSize()), line);
        }
      break;
      }

    case modkit::UiNodeKind::KeyValue: {
      if(y < clipTop || y + h > clipBottom)
        break;
      const auto& valFnt = (node.tone == modkit::PanelTone::Warn)
          ? fRed
          : (node.tone == modkit::PanelTone::Muted ? fNorm : fHi);
      const auto& lblFnt = (node.tone == modkit::PanelTone::Warn) ? fRed : fNorm;
      const int baseY    = y + (h + int(fNorm.pixelSize())) / 2 - int(1 * scale);
      const std::string lbl = resolveLocalizedText(node.label, ctx.registry, ctx.locale);
      const std::string val = resolveNodeText(ctx, node, node.value);
      if(!val.empty()) {
        const int vw = std::min(w / 2 + int(40 * scale), valFnt.textSize(val).w);
        const std::string valTxt = valFnt.elideText(val, vw);
        const int realVw = valFnt.textSize(valTxt).w;
        const int maxLblW = std::max(int(36 * scale), w - realVw - int(8 * scale));
        lblFnt.drawText(p, x, baseY, lblFnt.elideText(lbl, maxLblW));
        valFnt.drawText(p, x + w - realVw, baseY, valTxt);
        } else {
        lblFnt.drawText(p, x, baseY, lblFnt.elideText(lbl, w));
        }
      break;
      }

    case modkit::UiNodeKind::Bar: {
      if(y < clipTop || y + h > clipBottom)
        break;
      float progress = node.progress;
      if(!node.bind.empty() && ctx.resolver != nullptr && ctx.resolver->getFloat) {
        float bv = progress;
        if(ctx.resolver->getFloat(node.bind, bv) && std::isfinite(bv))
          progress = std::clamp(bv, 0.f, 1.f);
        }
      const std::string lbl = resolveLocalizedText(node.label, ctx.registry, ctx.locale);
      const std::string txt = resolveNodeText(ctx, node, node.text);

      const int trackH = (node.height > 0)
          ? std::max(int(8 * scale), spx(node.height, scale))
          : int((ctx.compact ? 11 : 14) * scale);
      int trackY = y;
      if(!lbl.empty() || !txt.empty()) {
        const int baseY = y + int(fNorm.pixelSize());
        const auto& vf  = toneFont(node.tone, fHi, fHi, fRed);
        if(!txt.empty()) {
          const int tw = vf.textSize(txt).w;
          const int maxLblW = std::max(int(32 * scale), w - tw - int(8 * scale));
          if(!lbl.empty())
            fNorm.drawText(p, x, baseY, fNorm.elideText(lbl, maxLblW));
          vf.drawText(p, x + w - tw, baseY, txt);
          } else {
          fNorm.drawText(p, x, baseY, fNorm.elideText(lbl, w));
          }
        trackY = y + int(fNorm.pixelSize()) + int(4 * scale);
        } else if(h > trackH) {
        trackY = y;
        }

      p.setBrush(Brush(Color(0.04f, 0.03f, 0.025f, 0.86f), Painter::Alpha));
      p.drawRect(x, trackY, w, trackH);

      const int inset  = std::max(1, int(2 * scale));
      const int innerW = std::max(0, w - inset * 2);
      const int innerH = std::max(1, trackH - inset * 2);
      const int fillW  = int(std::lround(float(innerW) * std::clamp(progress, 0.f, 1.f)));
      if(fillW > 0) {
        p.setBrush(Brush(accentBase, Painter::Alpha));
        p.drawRect(x + inset, trackY + inset, fillW, innerH);
        const int sheenH = std::max(1, innerH / 3);
        p.setBrush(Brush(Color(1.f, 0.95f, 0.85f, 0.16f), Painter::Alpha));
        p.drawRect(x + inset, trackY + inset, fillW, sheenH);
        }
      drawFrame(p, x, trackY, w, trackH, ruleH, Color(0.72f, 0.58f, 0.36f, 0.50f));
      break;
      }

    case modkit::UiNodeKind::Badge: {
      if(y < clipTop || y + h > clipBottom)
        break;
      const auto& bf = toneFont(node.tone, fNorm, fHi, fRed);
      const int padX = int((ctx.compact ? 8 : 10) * scale);
      const int maxTxtW = std::max(int(24 * scale), w - padX * 2);
      const std::string txt = bf.elideText(resolveNodeText(ctx, node, node.text), maxTxtW);
      const int tw = bf.textSize(txt).w;
      const int bw = std::min(w, tw + padX * 2);
      int bx = x;
      if(node.align == modkit::UiAlign::Center)
        bx = x + std::max(0, (w - bw) / 2);
      else if(node.align == modkit::UiAlign::Right)
        bx = x + std::max(0, w - bw);

      p.setBrush(Brush(resolveAccentColor(ctx.theme, node.tone, 0.22f), Painter::Alpha));
      p.drawRect(bx, y, bw, h);
      drawFrame(p, bx, y, bw, h, ruleH, resolveAccentColor(ctx.theme, node.tone, 0.58f));
      p.setBrush(Brush(accentBase, Painter::Alpha));
      p.drawRect(bx, y, std::max(2, int(3 * scale)), h);
      const int baseY = y + (h + int(bf.pixelSize())) / 2 - int(1 * scale);
      bf.drawText(p, bx + (bw - tw) / 2, baseY, txt);
      break;
      }

    case modkit::UiNodeKind::Button: {
      if(y < clipTop || y + h > clipBottom)
        break;
      const bool sel = !node.id.empty() && ctx.selectedControlId == node.id;
      const bool hov = !node.id.empty() && ctx.hoveredControlId  == node.id;
      if((node.flags & modkit::UiNodeFlag::Transparent) == 0) {
        if(sel && isEn) {
          p.setBrush(Brush(Color(0.36f, 0.26f, 0.11f, 0.65f), Painter::Alpha));
          p.drawRect(x, y, w, h);
          p.setBrush(Brush(resolveAccentColor(ctx.theme, node.tone, 0.92f), Painter::Alpha));
          p.drawRect(x, y, std::max(2, int(3 * scale)), h);
          } else if(hov && isEn) {
          p.setBrush(Brush(Color(0.24f, 0.19f, 0.12f, 0.55f), Painter::Alpha));
          p.drawRect(x, y, w, h);
          } else {
          p.setBrush(Brush(Color(0.14f, 0.11f, 0.08f, 0.45f), Painter::Alpha));
          p.drawRect(x, y, w, h);
          }
        drawFrame(p, x, y, w, h, ruleH,
                  sel ? resolveAccentColor(ctx.theme, node.tone, 0.72f)
                      : Color(0.62f, 0.50f, 0.34f, 0.35f));
        }

      const auto& bf = !isEn ? fRed : ((sel || hov) ? fHi : toneFont(node.tone, fNorm, fHi, fRed));
      const std::string rawCap = node.label.empty() ? (node.text.empty() ? node.id : node.text) : node.label;
      const std::string lbl = bf.elideText(resolveNodeText(ctx, node, rawCap), std::max(1, w - int(12 * scale)));
      const int lw = bf.textSize(lbl).w;
      const int baseY = y + (h + int(bf.pixelSize())) / 2 - int(1 * scale);
      int tx = x + (w - lw) / 2;
      if(node.align == modkit::UiAlign::Left && (node.flags & modkit::UiNodeFlag::Centered) == 0 && !node.rect.hasRect)
        tx = x + (w - lw) / 2;
      else if(node.align == modkit::UiAlign::Left && node.rect.hasRect && (node.flags & modkit::UiNodeFlag::Centered) == 0)
        tx = x + int(6 * scale);
      else if(node.align == modkit::UiAlign::Right)
        tx = x + std::max(0, w - lw - int(6 * scale));
      bf.drawText(p, tx, baseY, lbl);
      if(ctx.controlHits != nullptr && !node.id.empty()) {
        ControlHit hit;
        hit.kind    = modkit::UiNodeKind::Button;
        hit.id      = node.id;
        hit.enabled = isEn;
        hit.x = x; hit.y = y; hit.w = w; hit.h = h;
        ctx.controlHits->push_back(std::move(hit));
        }
      break;
      }

    case modkit::UiNodeKind::ItemPreview: {
      if(y < clipTop || y + h > clipBottom)
        break;
      const int sz = std::min(w, h);
      const int bx = x + std::max(0, (w - sz) / 2);
      const int by = y;
      const int inset = std::max(4, int(6 * scale));
      p.setBrush(Brush(Color(0.05f, 0.04f, 0.03f, 0.75f), Painter::Alpha));
      p.drawRect(bx, by, sz, sz);
      const Texture2d* slot = ctx.slotTex;
      if(slot == nullptr && ctx.theme != nullptr && !ctx.theme->slotTex.empty())
        slot = Resources::loadTexture(ctx.theme->slotTex);
      if(slot != nullptr) {
        p.setBrush(*slot);
        p.drawRect(bx, by, sz, sz, 0, 0, slot->w(), slot->h());
        } else {
        drawFrame(p, bx, by, sz, sz, ruleH, Color(0.72f, 0.58f, 0.36f, 0.55f));
        }
      if(ctx.previewRenderer != nullptr && !node.itemId.empty()) {
        if(auto* world = GameHost::inst().activeWorld()) {
          if(const auto* arch = world->contentRegistry().findItem(node.itemId)) {
            if(!arch->record.visual.empty() &&
               Item::drawInventoryRecord(*ctx.previewRenderer, arch->record,
                                         bx + inset, by + inset,
                                         sz - inset * 2, sz - inset * 2,
                                         node.spin ? ctx.previewSpinDeg : 0.f)) {
              if(ctx.previewDraws != nullptr)
                ++(*ctx.previewDraws);
              }
            }
          }
        }
      break;
      }

    case modkit::UiNodeKind::Image: {
      if(y < clipTop || y + h > clipBottom)
        break;
      const Texture2d* tex = nullptr;
      if(ctx.resolver != nullptr && ctx.resolver->getTexture)
        tex = ctx.resolver->getTexture(node.bind.empty() ? node.texture : node.bind);
      if(tex == nullptr && !node.texture.empty())
        tex = Resources::loadTexture(node.texture);
      const int dw = (node.width > 0)
          ? std::min(w, spx(node.width, scale))
          : (node.rect.hasRect ? w : (tex ? std::min(w, spx(tex->w(), scale)) : std::min(w, h)));
      int dx = x;
      if(node.align == modkit::UiAlign::Center)
        dx = x + std::max(0, (w - dw) / 2);
      else if(node.align == modkit::UiAlign::Right)
        dx = x + std::max(0, w - dw);
      if(tex != nullptr && !tex->isEmpty()) {
        p.setBrush(*tex);
        p.drawRect(dx, y, dw, h, 0, 0, tex->w(), tex->h());
        } else if(!node.texture.empty() && (node.flags & modkit::UiNodeFlag::Transparent) == 0) {
        p.setBrush(Brush(Color(0.08f, 0.06f, 0.05f, 0.65f), Painter::Alpha));
        p.drawRect(dx, y, dw, h);
        }
      if(!node.rect.hasRect && (node.flags & modkit::UiNodeFlag::Transparent) == 0)
        drawFrame(p, dx, y, dw, h, ruleH, Color(0.72f, 0.58f, 0.36f, 0.42f));
      break;
      }

    case modkit::UiNodeKind::Divider: {
      if(y < clipTop || y + h > clipBottom)
        break;
      p.setBrush(Brush(Color(0.72f, 0.58f, 0.36f, 0.40f), Painter::Alpha));
      p.drawRect(x, y + h / 2, w, ruleH);
      break;
      }

    case modkit::UiNodeKind::Spacer:
      break;

    case modkit::UiNodeKind::Tabs:
    case modkit::UiNodeKind::List:
      paintTabsAndListNode(ctx, node, x, y, w, h, clipTop, clipBottom);
      break;

    case modkit::UiNodeKind::Toggle: {
      if(y < clipTop || y + h > clipBottom)
        break;
      bool checked = node.checked;
      if(!node.bind.empty() && ctx.resolver != nullptr && ctx.resolver->getBool)
        ctx.resolver->getBool(node.bind, checked);
      const bool sel = !node.id.empty() && ctx.selectedControlId == node.id;
      const bool hov = !node.id.empty() && ctx.hoveredControlId  == node.id;
      if(sel || hov) {
        p.setBrush(Brush(Color(0.24f, 0.18f, 0.10f, sel ? 0.42f : 0.28f), Painter::Alpha));
        p.drawRect(x, y, w, h);
        if(sel) {
          p.setBrush(Brush(accentBase, Painter::Alpha));
          p.drawRect(x, y, std::max(2, int(3 * scale)), h);
          }
        }

      const int swW = int(62 * scale);
      const int swH = std::max(int(18 * scale), h - int(8 * scale));
      const int swX = x + w - swW - int(4 * scale);
      const int swY = y + (h - swH) / 2;

      const auto& lf = !isEn ? fRed : (sel || hov ? fHi : fNorm);
      const int lblBase = y + (h + int(lf.pixelSize())) / 2 - int(1 * scale);
      const int maxLblW = std::max(int(40 * scale), swX - x - int(14 * scale));
      const std::string lbl = resolveLocalizedText(node.label, ctx.registry, ctx.locale);
      lf.drawText(p, x + int(6 * scale), lblBase, lf.elideText(lbl, maxLblW));

      const Color trackCol = !isEn
          ? Color(0.14f, 0.10f, 0.10f, 0.65f)
          : (checked ? Color(0.26f, 0.50f, 0.22f, 0.85f) : Color(0.10f, 0.08f, 0.06f, 0.82f));
      p.setBrush(Brush(trackCol, Painter::Alpha));
      p.drawRect(swX, swY, swW, swH);
      drawFrame(p, swX, swY, swW, swH, ruleH,
                checked ? Color(0.55f, 0.82f, 0.40f, 0.72f) : Color(0.65f, 0.52f, 0.34f, 0.50f));

      const int knobW = int(14 * scale);
      const int knobPad = std::max(2, int(2 * scale));
      const int knobX = checked ? (swX + swW - knobW - knobPad) : (swX + knobPad);
      p.setBrush(Brush(checked ? Color(0.92f, 0.78f, 0.42f, 0.95f) : Color(0.56f, 0.48f, 0.38f, 0.90f),
                       Painter::Alpha));
      p.drawRect(knobX, swY + knobPad, knobW, std::max(2, swH - knobPad * 2));

      const std::string stateTxt = checked ? "ON" : "OFF";
      const auto& sf = checked ? fHi : fNorm;
      const int stW = sf.textSize(stateTxt).w;
      const int stBase = swY + (swH + int(sf.pixelSize())) / 2 - int(1 * scale);
      const int stX = checked
          ? (swX + (swW - knobW - knobPad - stW) / 2)
          : (swX + knobW + knobPad + (swW - knobW - knobPad - stW) / 2);
      sf.drawText(p, stX, stBase, stateTxt);

      if(ctx.controlHits != nullptr && !node.id.empty()) {
        ControlHit hit;
        hit.kind    = modkit::UiNodeKind::Toggle;
        hit.id      = node.id;
        hit.enabled = isEn;
        hit.checked = checked;
        hit.x = x; hit.y = y; hit.w = w; hit.h = h;
        ctx.controlHits->push_back(std::move(hit));
        }
      break;
      }

    case modkit::UiNodeKind::Slider: {
      if(y < clipTop || y + h > clipBottom)
        break;
      float numVal = node.numValue;
      if(!node.bind.empty() && ctx.resolver != nullptr && ctx.resolver->getFloat) {
        float bv = numVal;
        if(ctx.resolver->getFloat(node.bind, bv))
          numVal = modkit::quantizeSliderValue(node.minVal, node.maxVal, node.step, bv);
        }
      const bool sel = !node.id.empty() && ctx.selectedControlId == node.id;
      const bool hov = !node.id.empty() && ctx.hoveredControlId  == node.id;
      const int baseY = y + int(fNorm.pixelSize());
      const std::string lbl = resolveLocalizedText(node.label, ctx.registry, ctx.locale);
      const std::string readout = formatSliderValue(numVal, node.unit);
      const auto& vf = !isEn ? fRed : fHi;
      const int rw = vf.textSize(readout).w;
      const int maxLblW = std::max(int(40 * scale), w - rw - int(10 * scale));
      const auto& lf = !isEn ? fRed : (sel || hov ? fHi : fNorm);
      lf.drawText(p, x, baseY, lf.elideText(lbl, maxLblW));
      vf.drawText(p, x + w - rw, baseY, readout);

      const int trackH = int(12 * scale);
      const int trackY = y + int(fNorm.pixelSize()) + int(7 * scale);
      const int thumbW = std::max(int(8 * scale), int(10 * scale));
      const int trackX = x + thumbW / 2;
      const int trackW = std::max(1, w - thumbW);

      p.setBrush(Brush(Color(0.04f, 0.03f, 0.025f, 0.88f), Painter::Alpha));
      p.drawRect(trackX, trackY, trackW, trackH);

      const float span = std::max(1e-5f, node.maxVal - node.minVal);
      const float frac = std::clamp((numVal - node.minVal) / span, 0.f, 1.f);
      const int inset  = std::max(1, int(2 * scale));
      const int fillW  = int(std::lround(float(std::max(0, trackW - inset * 2)) * frac));
      if(fillW > 0) {
        p.setBrush(Brush(resolveAccentColor(ctx.theme, node.tone, isEn ? 0.90f : 0.45f), Painter::Alpha));
        p.drawRect(trackX + inset, trackY + inset, fillW, std::max(1, trackH - inset * 2));
        }
      drawFrame(p, trackX, trackY, trackW, trackH, ruleH,
                sel ? Color(0.92f, 0.72f, 0.32f, 0.82f) : Color(0.72f, 0.58f, 0.36f, 0.52f));

      const Texture2d* knobTex = (ctx.theme != nullptr && !ctx.theme->sliderKnobTex.empty())
          ? Resources::loadTexture(ctx.theme->sliderKnobTex)
          : nullptr;
      const int thumbX = trackX + int(std::lround(float(trackW) * frac)) - thumbW / 2;
      const int thumbY = trackY - int(2 * scale);
      const int thumbH = trackH + int(4 * scale);
      if(knobTex != nullptr && !knobTex->isEmpty()) {
        p.setBrush(*knobTex);
        p.drawRect(thumbX, thumbY, thumbW, thumbH, 0, 0, knobTex->w(), knobTex->h());
        } else {
        p.setBrush(Brush(sel || hov ? Color(0.96f, 0.78f, 0.36f, 0.98f) : Color(0.84f, 0.66f, 0.30f, 0.94f),
                         Painter::Alpha));
        p.drawRect(thumbX, thumbY, thumbW, thumbH);
        drawFrame(p, thumbX, thumbY, thumbW, thumbH, ruleH, Color(0.12f, 0.08f, 0.04f, 0.90f));
        }

      if(ctx.controlHits != nullptr && !node.id.empty()) {
        ControlHit hit;
        hit.kind    = modkit::UiNodeKind::Slider;
        hit.id      = node.id;
        hit.enabled = isEn;
        hit.x = x; hit.y = y; hit.w = w; hit.h = h;
        hit.trackX  = trackX;
        hit.trackW  = trackW;
        hit.minVal  = node.minVal;
        hit.maxVal  = node.maxVal;
        hit.step    = node.step;
        hit.numVal  = numVal;
        ctx.controlHits->push_back(std::move(hit));
        }
      break;
      }

    case modkit::UiNodeKind::Input: {
      if(y < clipTop || y + h > clipBottom)
        break;
      const bool editing = !node.id.empty() && ctx.editingInputId == node.id;
      const bool sel     = !node.id.empty() && ctx.selectedControlId == node.id;
      const bool hov     = !node.id.empty() && ctx.hoveredControlId  == node.id;
      const std::string lbl = resolveLocalizedText(node.label, ctx.registry, ctx.locale);

      int boxY = y;
      if(!lbl.empty()) {
        const auto& lf = !isEn ? fRed : (editing || sel ? fHi : fNorm);
        lf.drawText(p, x, y + int(lf.pixelSize()), lf.elideText(lbl, w));
        boxY = y + int(fNorm.pixelSize()) + int(4 * scale);
        }
      const int boxH = std::max(int(fNorm.pixelSize()) + int(10 * scale), y + h - boxY);

      p.setBrush(Brush(editing ? Color(0.10f, 0.08f, 0.05f, 0.92f) : Color(0.05f, 0.04f, 0.03f, 0.85f),
                       Painter::Alpha));
      p.drawRect(x, boxY, w, boxH);
      drawFrame(p, x, boxY, w, boxH, ruleH,
                editing ? Color(0.95f, 0.74f, 0.30f, 0.95f)
                        : (sel || hov ? Color(0.84f, 0.66f, 0.32f, 0.75f)
                                      : Color(0.65f, 0.52f, 0.34f, 0.45f)));
      if(editing) {
        p.setBrush(Brush(Color(0.95f, 0.74f, 0.30f, 0.95f), Painter::Alpha));
        p.drawRect(x, boxY, std::max(2, int(3 * scale)), boxH);
        }

      const std::string boundVal = editing ? std::string(ctx.editingInputText)
                                           : resolveNodeText(ctx, node, node.value);
      const std::string_view shown = boundVal;
      const int padX  = int(8 * scale);
      const int maxTW = std::max(1, w - padX * 2);
      const int baseY = boxY + (boxH + int(fNorm.pixelSize())) / 2 - int(1 * scale);

      if(!shown.empty()) {
        const std::string txt = fHi.elideText(shown, maxTW);
        fHi.drawText(p, x + padX, baseY, txt);
        if(editing && ctx.caretVisible) {
          const int cx = x + padX + fHi.textSize(txt).w + int(1 * scale);
          p.setBrush(Brush(Color(0.96f, 0.82f, 0.40f, 0.95f), Painter::Alpha));
          p.drawRect(std::min(cx, x + w - padX), boxY + int(4 * scale),
                     std::max(1, int(2 * scale)), std::max(4, boxH - int(8 * scale)));
          }
        } else {
        if(!node.placeholder.empty()) {
          const std::string ph = fNorm.elideText(
              resolveLocalizedText(node.placeholder, ctx.registry, ctx.locale), maxTW);
          fNorm.drawText(p, x + padX, baseY, ph);
          }
        if(editing && ctx.caretVisible) {
          p.setBrush(Brush(Color(0.96f, 0.82f, 0.40f, 0.95f), Painter::Alpha));
          p.drawRect(x + padX, boxY + int(4 * scale),
                     std::max(1, int(2 * scale)), std::max(4, boxH - int(8 * scale)));
          }
        }

      if(ctx.controlHits != nullptr && !node.id.empty()) {
        ControlHit hit;
        hit.kind      = modkit::UiNodeKind::Input;
        hit.id        = node.id;
        hit.enabled   = isEn;
        hit.textVal   = boundVal;
        hit.maxLength = node.maxLength;
        hit.x = x; hit.y = boxY; hit.w = w; hit.h = boxH;
        ctx.controlHits->push_back(std::move(hit));
        }
      break;
      }

    case modkit::UiNodeKind::ItemGrid:
    case modkit::UiNodeKind::SaveSlotList:
    case modkit::UiNodeKind::DocumentView:
    case modkit::UiNodeKind::DialogChoices:
    case modkit::UiNodeKind::KeyBind:
    case modkit::UiNodeKind::ChoiceBox:
      paintSystemNode(ctx, node, x, y, w, h, clipTop, clipBottom);
      break;
    }
  }
