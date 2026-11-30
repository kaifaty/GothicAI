#include "moduirenderer.h"

#include <algorithm>
#include <cmath>

#include "gothic.h"
#include "graphics/inventoryrenderer.h"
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

Color toneAccentColor(modkit::PanelTone tone, float alpha) {
  switch(tone) {
    case modkit::PanelTone::Accent: return Color(0.88f, 0.56f, 0.18f, alpha);
    case modkit::PanelTone::Good:   return Color(0.38f, 0.72f, 0.30f, alpha);
    case modkit::PanelTone::Warn:   return Color(0.82f, 0.24f, 0.18f, alpha);
    case modkit::PanelTone::Muted:  return Color(0.48f, 0.50f, 0.54f, alpha);
    case modkit::PanelTone::Normal: return Color(0.76f, 0.60f, 0.28f, alpha);
    }
  return Color(0.76f, 0.60f, 0.28f, alpha);
  }

std::string elideText(const GthFont& fnt, std::string_view text, int maxW) {
  if(maxW <= 0 || text.empty() || fnt.textSize(text).w <= maxW)
    return std::string(text);
  static constexpr std::string_view ell = "...";
  const int ellW = fnt.textSize(ell).w;
  if(maxW <= ellW)
    return std::string(ell);
  std::string out(text);
  while(!out.empty() && fnt.textSize(out).w + ellW > maxW) {
    out.pop_back();
    while(!out.empty() && (uint8_t(out.back()) & 0xC0u) == 0x80u)
      out.pop_back();
    }
  out += ell;
  return out;
  }

int spx(int32_t v, float scale) {
  return int(float(v) * scale);
  }

int baseLineH(const GthFont& fnt, float scale, bool compact) {
  return std::max(int(fnt.pixelSize()) + int((compact ? 6 : 8) * scale),
                  int((compact ? 20 : 24) * scale));
  }

int defaultGapPx(float scale, bool compact) {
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
    if(n.kind == modkit::UiNodeKind::ItemPreview)
      return true;
    if(containsItemPreview(n.children))
      return true;
    }
  return false;
  }

void ModUiRenderer::collectButtons(const std::vector<modkit::UiNode>& nodes,
                                   std::vector<std::pair<std::string, bool>>& out) {
  for(const auto& n : nodes) {
    if(n.kind == modkit::UiNodeKind::Button && !n.id.empty())
      out.emplace_back(n.id, n.enabled);
    if(!n.children.empty())
      collectButtons(n.children, out);
    }
  }

int ModUiRenderer::measureList(const std::vector<modkit::UiNode>& nodes, int availW,
                               float scale, bool compact, int defaultGap) {
  if(nodes.empty())
    return 0;
  const int gap = (defaultGap >= 0) ? defaultGap : defaultGapPx(scale, compact);
  int total = 0;
  for(size_t i = 0; i < nodes.size(); ++i) {
    total += measureNode(nodes[i], availW, scale, compact);
    if(i + 1 < nodes.size())
      total += gap;
    }
  return total;
  }

int ModUiRenderer::measureNode(const modkit::UiNode& node, int availW,
                               float scale, bool compact) {
  const auto& fNorm = Resources::font(Resources::FontType::Normal, scale);
  const auto& fHi   = Resources::font(Resources::FontType::Hi,     scale);
  const auto& fRed  = Resources::font(Resources::FontType::Red,    scale);
  const int   lineH = baseLineH(fNorm, scale, compact);
  const int   dGap  = defaultGapPx(scale, compact);

  switch(node.kind) {
    case modkit::UiNodeKind::VStack: {
      const int pad = (node.pad >= 0) ? spx(node.pad, scale) : 0;
      const int gap = (node.gap >= 0) ? spx(node.gap, scale) : dGap;
      const int innerW = std::max(1, availW - pad * 2);
      return pad * 2 + measureList(node.children, innerW, scale, compact, gap);
      }
    case modkit::UiNodeKind::HStack: {
      const int pad = (node.pad >= 0) ? spx(node.pad, scale) : 0;
      const int gap = (node.gap >= 0) ? spx(node.gap, scale) : int((compact ? 6 : 10) * scale);
      const int innerW = std::max(1, availW - pad * 2);
      const auto colW  = computeHStackWidths(node.children, innerW, gap, scale);
      int maxH = 0;
      for(size_t i = 0; i < node.children.size(); ++i)
        maxH = std::max(maxH, measureNode(node.children[i], colW[i], scale, compact));
      return pad * 2 + maxH;
      }
    case modkit::UiNodeKind::Card: {
      const int pad = (node.pad >= 0) ? spx(node.pad, scale) : int((compact ? 8 : 10) * scale);
      const int gap = (node.gap >= 0) ? spx(node.gap, scale) : dGap;
      const int innerW = std::max(1, availW - pad * 2);
      int h = pad * 2;
      if(!node.title.empty()) {
        h += int(fHi.pixelSize()) + int(6 * scale);
        if(!node.children.empty())
          h += int(4 * scale);
        }
      h += measureList(node.children, innerW, scale, compact, gap);
      return h;
      }
    case modkit::UiNodeKind::Text: {
      const auto& fnt = toneFont(node.tone, fNorm, fHi, fRed);
      if(node.text.empty())
        return int(fnt.pixelSize());
      if(node.wrap && availW > 0) {
        const auto sz = fnt.textSize(availW, node.text);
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
    }
  return lineH;
  }

void ModUiRenderer::paintList(PaintContext& ctx, const std::vector<modkit::UiNode>& nodes,
                              int x, int y, int w, int clipTop, int clipBottom, int defaultGap) {
  if(nodes.empty())
    return;
  const int gap = (defaultGap >= 0) ? defaultGap : defaultGapPx(ctx.scale, ctx.compact);
  int cy = y;
  for(size_t i = 0; i < nodes.size(); ++i) {
    const int ch = measureNode(nodes[i], w, ctx.scale, ctx.compact);
    paintNode(ctx, nodes[i], x, cy, w, ch, clipTop, clipBottom);
    cy += ch;
    if(i + 1 < nodes.size())
      cy += gap;
    }
  }

void ModUiRenderer::paintNode(PaintContext& ctx, const modkit::UiNode& node,
                              int x, int y, int w, int h, int clipTop, int clipBottom) {
  if(y + h <= clipTop || y >= clipBottom)
    return;

  Painter&    p     = ctx.painter;
  const float scale = ctx.scale;
  const auto& fNorm = Resources::font(Resources::FontType::Normal, scale);
  const auto& fHi   = Resources::font(Resources::FontType::Hi,     scale);
  const auto& fRed  = Resources::font(Resources::FontType::Red,    scale);
  const int   ruleH = std::max(1, int(scale));
  const int   dGap  = defaultGapPx(scale, ctx.compact);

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
        const int ch = measureNode(node.children[i], colW[i], scale, ctx.compact);
        paintNode(ctx, node.children[i], cx, y + pad, colW[i], ch, clipTop, clipBottom);
        cx += colW[i] + gap;
        }
      break;
      }

    case modkit::UiNodeKind::Card: {
      const int pad = (node.pad >= 0) ? spx(node.pad, scale) : int((ctx.compact ? 8 : 10) * scale);
      const int gap = (node.gap >= 0) ? spx(node.gap, scale) : dGap;
      const int drawTop = std::max(y, clipTop);
      const int drawBot = std::min(y + h, clipBottom);
      if(drawBot > drawTop) {
        p.setBrush(Brush(Color(0.05f, 0.04f, 0.03f, 0.58f), Painter::Alpha));
        p.drawRect(x, drawTop, w, drawBot - drawTop);
        if(y >= clipTop && y + h <= clipBottom)
          drawFrame(p, x, y, w, h, ruleH, toneAccentColor(node.tone, 0.42f));
        if(node.tone == modkit::PanelTone::Accent || node.tone == modkit::PanelTone::Good ||
           node.tone == modkit::PanelTone::Warn) {
          p.setBrush(Brush(toneAccentColor(node.tone, 0.85f), Painter::Alpha));
          p.drawRect(x, drawTop, std::max(2, int(3 * scale)), drawBot - drawTop);
          }
        }
      int cy = y + pad;
      const int innerX = x + pad;
      const int innerW = std::max(1, w - pad * 2);
      if(!node.title.empty()) {
        const int titleBase = cy + int(fHi.pixelSize());
        if(cy >= clipTop && titleBase <= clipBottom) {
          const auto& tf = (node.tone == modkit::PanelTone::Warn) ? fRed : fHi;
          tf.drawText(p, innerX, titleBase, elideText(tf, node.title, innerW));
          p.setBrush(Brush(toneAccentColor(node.tone, 0.35f), Painter::Alpha));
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
      const auto& fnt = toneFont(node.tone, fNorm, fHi, fRed);
      if(node.text.empty())
        break;
      if(node.wrap) {
        const AlignFlag align = (node.align == modkit::UiAlign::Center)
            ? AlignHCenter
            : (node.align == modkit::UiAlign::Right ? AlignRight : AlignLeft);
        const int availH = std::max(int(fnt.pixelSize()), std::min(h, clipBottom - y));
        fnt.drawText(p, x, y + int(fnt.pixelSize()), w, availH, node.text, align);
        } else {
        const std::string line = elideText(fnt, node.text, w);
        const int tw = fnt.textSize(line).w;
        int tx = x;
        if(node.align == modkit::UiAlign::Center)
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
      if(!node.value.empty()) {
        const int vw = std::min(w / 2 + int(40 * scale), valFnt.textSize(node.value).w);
        const std::string valTxt = elideText(valFnt, node.value, vw);
        const int realVw = valFnt.textSize(valTxt).w;
        const int maxLblW = std::max(int(36 * scale), w - realVw - int(8 * scale));
        lblFnt.drawText(p, x, baseY, elideText(lblFnt, node.label, maxLblW));
        valFnt.drawText(p, x + w - realVw, baseY, valTxt);
        } else {
        lblFnt.drawText(p, x, baseY, elideText(lblFnt, node.label, w));
        }
      break;
      }

    case modkit::UiNodeKind::Bar: {
      if(y < clipTop || y + h > clipBottom)
        break;
      const int trackH = (node.height > 0)
          ? std::max(int(8 * scale), spx(node.height, scale))
          : int((ctx.compact ? 11 : 14) * scale);
      int trackY = y;
      if(!node.label.empty() || !node.text.empty()) {
        const int baseY = y + int(fNorm.pixelSize());
        const auto& vf  = toneFont(node.tone, fHi, fHi, fRed);
        if(!node.text.empty()) {
          const int tw = vf.textSize(node.text).w;
          const int maxLblW = std::max(int(32 * scale), w - tw - int(8 * scale));
          if(!node.label.empty())
            fNorm.drawText(p, x, baseY, elideText(fNorm, node.label, maxLblW));
          vf.drawText(p, x + w - tw, baseY, node.text);
          } else {
          fNorm.drawText(p, x, baseY, elideText(fNorm, node.label, w));
          }
        trackY = y + int(fNorm.pixelSize()) + int(4 * scale);
        }

      p.setBrush(Brush(Color(0.04f, 0.03f, 0.025f, 0.86f), Painter::Alpha));
      p.drawRect(x, trackY, w, trackH);

      const int inset  = std::max(1, int(2 * scale));
      const int innerW = std::max(0, w - inset * 2);
      const int innerH = std::max(1, trackH - inset * 2);
      const int fillW  = int(std::lround(float(innerW) * std::clamp(node.progress, 0.f, 1.f)));
      if(fillW > 0) {
        p.setBrush(Brush(toneAccentColor(node.tone, 0.90f), Painter::Alpha));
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
      const std::string txt = elideText(bf, node.text, maxTxtW);
      const int tw = bf.textSize(txt).w;
      const int bw = std::min(w, tw + padX * 2);
      int bx = x;
      if(node.align == modkit::UiAlign::Center)
        bx = x + std::max(0, (w - bw) / 2);
      else if(node.align == modkit::UiAlign::Right)
        bx = x + std::max(0, w - bw);

      p.setBrush(Brush(toneAccentColor(node.tone, 0.22f), Painter::Alpha));
      p.drawRect(bx, y, bw, h);
      drawFrame(p, bx, y, bw, h, ruleH, toneAccentColor(node.tone, 0.58f));
      p.setBrush(Brush(toneAccentColor(node.tone, 0.90f), Painter::Alpha));
      p.drawRect(bx, y, std::max(2, int(3 * scale)), h);
      const int baseY = y + (h + int(bf.pixelSize())) / 2 - int(1 * scale);
      bf.drawText(p, bx + (bw - tw) / 2, baseY, txt);
      break;
      }

    case modkit::UiNodeKind::Button: {
      if(y < clipTop || y + h > clipBottom)
        break;
      const bool sel = !node.id.empty() && ctx.selectedButtonId == node.id;
      const bool hov = !node.id.empty() && ctx.hoveredButtonId  == node.id;
      if(sel && node.enabled) {
        p.setBrush(Brush(Color(0.36f, 0.26f, 0.11f, 0.65f), Painter::Alpha));
        p.drawRect(x, y, w, h);
        p.setBrush(Brush(toneAccentColor(node.tone, 0.92f), Painter::Alpha));
        p.drawRect(x, y, std::max(2, int(3 * scale)), h);
        } else if(hov && node.enabled) {
        p.setBrush(Brush(Color(0.24f, 0.19f, 0.12f, 0.55f), Painter::Alpha));
        p.drawRect(x, y, w, h);
        } else {
        p.setBrush(Brush(Color(0.14f, 0.11f, 0.08f, 0.45f), Painter::Alpha));
        p.drawRect(x, y, w, h);
        }
      drawFrame(p, x, y, w, h, ruleH,
                sel ? toneAccentColor(node.tone, 0.72f) : Color(0.62f, 0.50f, 0.34f, 0.35f));

      const auto& bf = !node.enabled ? fRed : ((sel || hov) ? fHi : toneFont(node.tone, fNorm, fHi, fRed));
      const std::string lbl = elideText(bf, node.label.empty() ? node.id : node.label, std::max(1, w - int(12 * scale)));
      const int lw = bf.textSize(lbl).w;
      const int baseY = y + (h + int(bf.pixelSize())) / 2 - int(1 * scale);
      bf.drawText(p, x + (w - lw) / 2, baseY, lbl);
      if(ctx.buttonHits != nullptr && !node.id.empty())
        ctx.buttonHits->push_back(ButtonHit{node.id, node.enabled, x, y, w, h});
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
      if(ctx.slotTex != nullptr) {
        p.setBrush(*ctx.slotTex);
        p.drawRect(bx, by, sz, sz, 0, 0, ctx.slotTex->w(), ctx.slotTex->h());
        } else {
        drawFrame(p, bx, by, sz, sz, ruleH, Color(0.72f, 0.58f, 0.36f, 0.55f));
        }
      if(ctx.previewRenderer != nullptr && !node.itemId.empty()) {
        if(auto* world = Gothic::inst().world()) {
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
      const auto* tex = Resources::loadTexture(node.texture);
      const int dw = (node.width > 0)
          ? std::min(w, spx(node.width, scale))
          : (tex ? std::min(w, spx(tex->w(), scale)) : std::min(w, h));
      int dx = x;
      if(node.align == modkit::UiAlign::Center)
        dx = x + std::max(0, (w - dw) / 2);
      else if(node.align == modkit::UiAlign::Right)
        dx = x + std::max(0, w - dw);
      if(tex != nullptr) {
        p.setBrush(*tex);
        p.drawRect(dx, y, dw, h, 0, 0, tex->w(), tex->h());
        } else {
        p.setBrush(Brush(Color(0.08f, 0.06f, 0.05f, 0.65f), Painter::Alpha));
        p.drawRect(dx, y, dw, h);
        }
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
    }
  }
