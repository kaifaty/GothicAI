#include "moduirenderer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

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
    while(!out.empty() && (uint8_t(out.back()) & 0xC0u) == 0x80u)
      out.pop_back();
    if(!out.empty())
      out.pop_back();
    }
  out += ell;
  return out;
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

void ModUiRenderer::collectControls(const std::vector<modkit::UiNode>& nodes,
                                    std::vector<std::pair<std::string, bool>>& out) {
  for(const auto& n : nodes) {
    if(modkit::isInteractiveUiNode(n.kind) && !n.id.empty())
      out.emplace_back(n.id, n.enabled);
    if(!n.children.empty())
      collectControls(n.children, out);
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
      const bool sel = !node.id.empty() && ctx.selectedControlId == node.id;
      const bool hov = !node.id.empty() && ctx.hoveredControlId  == node.id;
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
      if(ctx.controlHits != nullptr && !node.id.empty()) {
        ControlHit hit;
        hit.kind    = modkit::UiNodeKind::Button;
        hit.id      = node.id;
        hit.enabled = node.enabled;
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

    case modkit::UiNodeKind::Tabs: {
      if(y < clipTop || y + h > clipBottom || node.options.empty())
        break;
      const int n    = int(node.options.size());
      const int gap  = int(6 * scale);
      const int tabW = std::max(int(48 * scale), (w - gap * (n - 1)) / n);
      const bool ctrlSel = !node.id.empty() && ctx.selectedControlId == node.id;

      // Baseline rule across the full tab bar
      p.setBrush(Brush(Color(0.72f, 0.58f, 0.36f, 0.45f), Painter::Alpha));
      p.drawRect(x, y + h - ruleH, w, ruleH);

      for(int i = 0; i < n; ++i) {
        const auto& opt = node.options[size_t(i)];
        const int tx = x + i * (tabW + gap);
        const int tw = (i + 1 == n) ? std::max(tabW, x + w - tx) : tabW;
        const bool isActive = (opt.id == node.selected);
        const bool isHover  = (!node.id.empty() && ctx.hoveredControlId == node.id && ctx.hoveredSubId == opt.id);

        if(isActive) {
          p.setBrush(Brush(Color(0.32f, 0.23f, 0.10f, 0.72f), Painter::Alpha));
          p.drawRect(tx, y, tw, h - ruleH);
          drawFrame(p, tx, y, tw, h, ruleH,
                    ctrlSel ? Color(0.92f, 0.72f, 0.32f, 0.85f) : Color(0.78f, 0.62f, 0.34f, 0.65f));
          p.setBrush(Brush(Color(0.92f, 0.70f, 0.26f, 0.96f), Painter::Alpha));
          p.drawRect(tx, y + h - std::max(2, int(3 * scale)), tw, std::max(2, int(3 * scale)));
          } else if(isHover && opt.enabled) {
          p.setBrush(Brush(Color(0.20f, 0.16f, 0.10f, 0.55f), Painter::Alpha));
          p.drawRect(tx, y, tw, h - ruleH);
          drawFrame(p, tx, y, tw, h - ruleH, ruleH, Color(0.62f, 0.50f, 0.32f, 0.40f));
          } else {
          p.setBrush(Brush(Color(0.08f, 0.06f, 0.045f, 0.58f), Painter::Alpha));
          p.drawRect(tx, y, tw, h - ruleH);
          drawFrame(p, tx, y, tw, h - ruleH, ruleH, Color(0.50f, 0.40f, 0.26f, 0.30f));
          }

        const auto& tf = !opt.enabled ? fRed : (isActive || isHover ? fHi : fNorm);
        std::string caption = opt.label;
        if(!opt.badge.empty())
          caption += " (" + opt.badge + ")";
        caption = elideText(tf, caption, std::max(1, tw - int(12 * scale)));
        const int cw = tf.textSize(caption).w;
        const int baseY = y + (h + int(tf.pixelSize())) / 2 - int(2 * scale);
        tf.drawText(p, tx + (tw - cw) / 2, baseY, caption);

        if(ctx.controlHits != nullptr && !node.id.empty()) {
          ControlHit hit;
          hit.kind    = modkit::UiNodeKind::Tabs;
          hit.id      = node.id;
          hit.subId   = opt.id;
          hit.enabled = node.enabled && opt.enabled;
          hit.x = tx; hit.y = y; hit.w = tw; hit.h = h;
          ctx.controlHits->push_back(std::move(hit));
          }
        }
      break;
      }

    case modkit::UiNodeKind::List: {
      if(y < clipTop || y + h > clipBottom)
        break;
      const int pad  = int(4 * scale);
      const int rowH = std::max(int(fNorm.pixelSize()) + int(8 * scale), int(24 * scale));
      const int vis  = std::max(1, std::min(int(node.maxVisible), std::max(1, int(node.options.size()))));
      const int maxScr = std::max(0, int(node.options.size()) - vis);
      int scr = 0;
      if(ctx.listScrolls != nullptr && !node.id.empty()) {
        if(auto it = ctx.listScrolls->find(node.id); it != ctx.listScrolls->end())
          scr = std::clamp(it->second, 0, maxScr);
        }

      const bool ctrlSel = !node.id.empty() && ctx.selectedControlId == node.id;
      p.setBrush(Brush(Color(0.04f, 0.03f, 0.025f, 0.72f), Painter::Alpha));
      p.drawRect(x, y, w, h);
      drawFrame(p, x, y, w, h, ruleH,
                ctrlSel ? Color(0.88f, 0.68f, 0.30f, 0.72f) : Color(0.68f, 0.54f, 0.34f, 0.45f));

      if(ctx.listBounds != nullptr && !node.id.empty())
        ctx.listBounds->push_back(ListBounds{node.id, x, y, w, h, maxScr});

      if(node.options.empty()) {
        const std::string emptyTxt = "No entries";
        const int baseY = y + (h + int(fNorm.pixelSize())) / 2 - int(1 * scale);
        fNorm.drawText(p, x + int(10 * scale), baseY, emptyTxt);
        break;
        }

      const int innerX = x + pad;
      const int innerW = std::max(1, w - pad * 2);
      for(int i = 0; i < vis && (scr + i) < int(node.options.size()); ++i) {
        const auto& opt = node.options[size_t(scr + i)];
        const int ry = y + pad + i * rowH;
        const bool isSelected = (opt.id == node.selected);
        const bool isHovered  = (!node.id.empty() && ctx.hoveredControlId == node.id && ctx.hoveredSubId == opt.id);

        if(isSelected) {
          p.setBrush(Brush(Color(0.32f, 0.23f, 0.10f, 0.60f), Painter::Alpha));
          p.drawRect(innerX, ry, innerW, rowH);
          p.setBrush(Brush(toneAccentColor(opt.tone, 0.92f), Painter::Alpha));
          p.drawRect(innerX, ry, std::max(2, int(3 * scale)), rowH);
          } else if(isHovered && opt.enabled) {
          p.setBrush(Brush(Color(0.22f, 0.17f, 0.10f, 0.38f), Painter::Alpha));
          p.drawRect(innerX, ry, innerW, rowH);
          }

        const auto& lf = !opt.enabled ? fRed : (isSelected ? fHi : toneFont(opt.tone, fNorm, fHi, fRed));
        const std::string rightTxt = !opt.value.empty() ? opt.value : opt.badge;
        const int baseY = ry + (rowH + int(lf.pixelSize())) / 2 - int(1 * scale);
        const int rightPad = int(8 * scale);
        int maxLblW = innerW - int(14 * scale);
        if(!rightTxt.empty()) {
          const auto& rf = !opt.enabled ? fRed : (isSelected ? fHi : fNorm);
          const int rw = std::min(innerW / 2, rf.textSize(rightTxt).w);
          const std::string rElided = elideText(rf, rightTxt, rw);
          const int realRw = rf.textSize(rElided).w;
          rf.drawText(p, innerX + innerW - rightPad - realRw, baseY, rElided);
          maxLblW = std::max(int(36 * scale), innerW - realRw - int(22 * scale));
          }
        lf.drawText(p, innerX + int(8 * scale), baseY, elideText(lf, opt.label, maxLblW));

        if(ctx.controlHits != nullptr && !node.id.empty()) {
          ControlHit hit;
          hit.kind    = modkit::UiNodeKind::List;
          hit.id      = node.id;
          hit.subId   = opt.id;
          hit.enabled = node.enabled && opt.enabled;
          hit.x = innerX; hit.y = ry; hit.w = innerW; hit.h = rowH;
          ctx.controlHits->push_back(std::move(hit));
          }
        }

      if(scr > 0) {
        const int uw = fHi.textSize("^").w;
        fHi.drawText(p, x + w - uw - int(4 * scale), y + int(fHi.pixelSize()), "^");
        }
      if(scr < maxScr) {
        const int dw = fHi.textSize("v").w;
        fHi.drawText(p, x + w - dw - int(4 * scale), y + h - int(3 * scale), "v");
        }
      break;
      }

    case modkit::UiNodeKind::Toggle: {
      if(y < clipTop || y + h > clipBottom)
        break;
      const bool sel = !node.id.empty() && ctx.selectedControlId == node.id;
      const bool hov = !node.id.empty() && ctx.hoveredControlId  == node.id;
      if(sel || hov) {
        p.setBrush(Brush(Color(0.24f, 0.18f, 0.10f, sel ? 0.42f : 0.28f), Painter::Alpha));
        p.drawRect(x, y, w, h);
        if(sel) {
          p.setBrush(Brush(Color(0.88f, 0.68f, 0.30f, 0.90f), Painter::Alpha));
          p.drawRect(x, y, std::max(2, int(3 * scale)), h);
          }
        }

      const int swW = int(62 * scale);
      const int swH = std::max(int(18 * scale), h - int(8 * scale));
      const int swX = x + w - swW - int(4 * scale);
      const int swY = y + (h - swH) / 2;

      const auto& lf = !node.enabled ? fRed : (sel || hov ? fHi : fNorm);
      const int lblBase = y + (h + int(lf.pixelSize())) / 2 - int(1 * scale);
      const int maxLblW = std::max(int(40 * scale), swX - x - int(14 * scale));
      lf.drawText(p, x + int(6 * scale), lblBase, elideText(lf, node.label, maxLblW));

      const Color trackCol = !node.enabled
          ? Color(0.14f, 0.10f, 0.10f, 0.65f)
          : (node.checked ? Color(0.26f, 0.50f, 0.22f, 0.85f) : Color(0.10f, 0.08f, 0.06f, 0.82f));
      p.setBrush(Brush(trackCol, Painter::Alpha));
      p.drawRect(swX, swY, swW, swH);
      drawFrame(p, swX, swY, swW, swH, ruleH,
                node.checked ? Color(0.55f, 0.82f, 0.40f, 0.72f) : Color(0.65f, 0.52f, 0.34f, 0.50f));

      const int knobW = int(14 * scale);
      const int knobPad = std::max(2, int(2 * scale));
      const int knobX = node.checked ? (swX + swW - knobW - knobPad) : (swX + knobPad);
      p.setBrush(Brush(node.checked ? Color(0.92f, 0.78f, 0.42f, 0.95f) : Color(0.56f, 0.48f, 0.38f, 0.90f),
                       Painter::Alpha));
      p.drawRect(knobX, swY + knobPad, knobW, std::max(2, swH - knobPad * 2));

      const std::string stateTxt = node.checked ? "ON" : "OFF";
      const auto& sf = node.checked ? fHi : fNorm;
      const int stW = sf.textSize(stateTxt).w;
      const int stBase = swY + (swH + int(sf.pixelSize())) / 2 - int(1 * scale);
      const int stX = node.checked
          ? (swX + (swW - knobW - knobPad - stW) / 2)
          : (swX + knobW + knobPad + (swW - knobW - knobPad - stW) / 2);
      sf.drawText(p, stX, stBase, stateTxt);

      if(ctx.controlHits != nullptr && !node.id.empty()) {
        ControlHit hit;
        hit.kind    = modkit::UiNodeKind::Toggle;
        hit.id      = node.id;
        hit.enabled = node.enabled;
        hit.checked = node.checked;
        hit.x = x; hit.y = y; hit.w = w; hit.h = h;
        ctx.controlHits->push_back(std::move(hit));
        }
      break;
      }

    case modkit::UiNodeKind::Slider: {
      if(y < clipTop || y + h > clipBottom)
        break;
      const bool sel = !node.id.empty() && ctx.selectedControlId == node.id;
      const bool hov = !node.id.empty() && ctx.hoveredControlId  == node.id;
      const int baseY = y + int(fNorm.pixelSize());
      const std::string readout = formatSliderValue(node.numValue, node.unit);
      const auto& vf = !node.enabled ? fRed : fHi;
      const int rw = vf.textSize(readout).w;
      const int maxLblW = std::max(int(40 * scale), w - rw - int(10 * scale));
      const auto& lf = !node.enabled ? fRed : (sel || hov ? fHi : fNorm);
      lf.drawText(p, x, baseY, elideText(lf, node.label, maxLblW));
      vf.drawText(p, x + w - rw, baseY, readout);

      const int trackH = int(12 * scale);
      const int trackY = y + int(fNorm.pixelSize()) + int(7 * scale);
      const int thumbW = std::max(int(8 * scale), int(10 * scale));
      const int trackX = x + thumbW / 2;
      const int trackW = std::max(1, w - thumbW);

      p.setBrush(Brush(Color(0.04f, 0.03f, 0.025f, 0.88f), Painter::Alpha));
      p.drawRect(trackX, trackY, trackW, trackH);

      const float span = std::max(1e-5f, node.maxVal - node.minVal);
      const float frac = std::clamp((node.numValue - node.minVal) / span, 0.f, 1.f);
      const int inset  = std::max(1, int(2 * scale));
      const int fillW  = int(std::lround(float(std::max(0, trackW - inset * 2)) * frac));
      if(fillW > 0) {
        p.setBrush(Brush(toneAccentColor(node.tone, node.enabled ? 0.90f : 0.45f), Painter::Alpha));
        p.drawRect(trackX + inset, trackY + inset, fillW, std::max(1, trackH - inset * 2));
        }
      drawFrame(p, trackX, trackY, trackW, trackH, ruleH,
                sel ? Color(0.92f, 0.72f, 0.32f, 0.82f) : Color(0.72f, 0.58f, 0.36f, 0.52f));

      const int thumbX = trackX + int(std::lround(float(trackW) * frac)) - thumbW / 2;
      const int thumbY = trackY - int(2 * scale);
      const int thumbH = trackH + int(4 * scale);
      p.setBrush(Brush(sel || hov ? Color(0.96f, 0.78f, 0.36f, 0.98f) : Color(0.84f, 0.66f, 0.30f, 0.94f),
                       Painter::Alpha));
      p.drawRect(thumbX, thumbY, thumbW, thumbH);
      drawFrame(p, thumbX, thumbY, thumbW, thumbH, ruleH, Color(0.12f, 0.08f, 0.04f, 0.90f));

      if(ctx.controlHits != nullptr && !node.id.empty()) {
        ControlHit hit;
        hit.kind    = modkit::UiNodeKind::Slider;
        hit.id      = node.id;
        hit.enabled = node.enabled;
        hit.x = x; hit.y = y; hit.w = w; hit.h = h;
        hit.trackX  = trackX;
        hit.trackW  = trackW;
        hit.minVal  = node.minVal;
        hit.maxVal  = node.maxVal;
        hit.step    = node.step;
        hit.numVal  = node.numValue;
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

      int boxY = y;
      if(!node.label.empty()) {
        const auto& lf = !node.enabled ? fRed : (editing || sel ? fHi : fNorm);
        lf.drawText(p, x, y + int(lf.pixelSize()), elideText(lf, node.label, w));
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

      const std::string_view shown = editing ? ctx.editingInputText : std::string_view(node.value);
      const int padX  = int(8 * scale);
      const int maxTW = std::max(1, w - padX * 2);
      const int baseY = boxY + (boxH + int(fNorm.pixelSize())) / 2 - int(1 * scale);

      if(!shown.empty()) {
        const std::string txt = elideText(fHi, shown, maxTW);
        fHi.drawText(p, x + padX, baseY, txt);
        if(editing && ctx.caretVisible) {
          const int cx = x + padX + fHi.textSize(txt).w + int(1 * scale);
          p.setBrush(Brush(Color(0.96f, 0.82f, 0.40f, 0.95f), Painter::Alpha));
          p.drawRect(std::min(cx, x + w - padX), boxY + int(4 * scale),
                     std::max(1, int(2 * scale)), std::max(4, boxH - int(8 * scale)));
          }
        } else {
        if(!node.placeholder.empty()) {
          const std::string ph = elideText(fNorm, node.placeholder, maxTW);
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
        hit.enabled   = node.enabled;
        hit.textVal   = node.value;
        hit.maxLength = node.maxLength;
        hit.x = x; hit.y = boxY; hit.w = w; hit.h = boxH;
        ctx.controlHits->push_back(std::move(hit));
        }
      break;
      }
    }
  }
