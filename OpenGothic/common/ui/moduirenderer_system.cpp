#include "moduirenderer.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "game/definitions/basescripts.h"
#include "game/definitions/nativebasecatalog.h"
#include "gothic.h"
#include "graphics/inventoryrenderer.h"
#include "modkit/contentregistry.h"
#include "resources.h"
#include "settings.h"
#include "utils/gthfont.h"
#include "utils/keycodec.h"
#include "world/objects/item.h"
#include "world/world.h"

using namespace Tempest;

namespace {

int spx(int32_t v, float scale) {
  return int(float(v) * scale);
  }

void drawFrame(Painter& p, int x, int y, int w, int h, int ruleH, const Color& col) {
  p.setBrush(Brush(col, Painter::Alpha));
  p.drawRect(x, y, w, ruleH);
  p.drawRect(x, y + h - ruleH, w, ruleH);
  p.drawRect(x, y, ruleH, h);
  p.drawRect(x + w - ruleH, y, ruleH, h);
  }

Color toTempestColor(const modkit::UiColorSpec& c, float alphaMul) {
  const float a = (float(c.a) / 255.f) * std::clamp(alphaMul, 0.f, 1.f);
  return Color(float(c.r) / 255.f, float(c.g) / 255.f, float(c.b) / 255.f, a);
  }

std::string_view trimView(std::string_view s) noexcept {
  while(!s.empty() && std::isspace(static_cast<unsigned char>(s.front())))
    s.remove_prefix(1);
  while(!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))
    s.remove_suffix(1);
  return s;
  }

std::string toLowerAscii(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for(char ch : s)
    out.push_back(char(std::tolower(static_cast<unsigned char>(ch))));
  return out;
  }

std::string lookupRegistryString(const modkit::ContentRegistry& reg,
                                 std::string_view id,
                                 std::string_view locale) {
  auto tryId = [&](std::string_view cand) -> std::string {
    const std::string_view txt = reg.findStringText(cand, locale);
    if(!txt.empty())
      return std::string(txt);
    if(const auto* entry = reg.findString(cand); entry != nullptr && !entry->disabled) {
      if(auto it = entry->text.find("en"); it != entry->text.end() && !it->second.empty())
        return it->second;
      if(!entry->text.empty() && !entry->text.begin()->second.empty())
        return entry->text.begin()->second;
      }
    return {};
    };

  if(auto r = tryId(id); !r.empty())
    return r;
  if(id.find(':') == std::string_view::npos) {
    if(auto r = tryId("gothic:" + std::string(id)); !r.empty())
      return r;
    if(auto r = tryId("base_gothic:" + std::string(id)); !r.empty())
      return r;
    }
  return {};
  }

bool evalVisibleAtom(const ModUiRenderer::PaintContext& ctx, std::string_view atom, bool inGame) {
  atom = trimView(atom);
  if(atom.empty())
    return true;
  if(atom == "true" || atom == "1")
    return true;
  if(atom == "false" || atom == "0")
    return false;

  if(ctx.resolver != nullptr) {
    if(ctx.resolver->getBool) {
      bool b = false;
      if(ctx.resolver->getBool(atom, b))
        return b;
      }
    if(ctx.resolver->getFloat) {
      float f = 0.f;
      if(ctx.resolver->getFloat(atom, f))
        return f != 0.f;
      }
    if(ctx.resolver->getInt) {
      int32_t iv = 0;
      if(ctx.resolver->getInt(atom, iv))
        return iv != 0;
      }
    }

  if(atom == "only_ingame" || atom == "gothic.in_game")
    return inGame;
  if(atom == "only_outgame")
    return !inGame;
  if(atom == "gothic.show_fps")
    return Gothic::inst().doFrate();
  if(atom == "gothic.show_clock")
    return Gothic::inst().doClock();
  if(atom == "opt.showHealthBar")
    return Settings::exists() ? Settings::options().showHealthBar : true;
  if(atom == "opt.showManaBar")
    return Settings::exists() ? (Settings::options().showManaBar != 0) : false;
  if(atom == "opt.showSwimBar")
    return Settings::exists() ? (Settings::options().showSwimBar != 0) : false;
  return false;
  }

bool evalVisibleExpr(const ModUiRenderer::PaintContext& ctx, std::string_view expr, bool inGame) {
  expr = trimView(expr);
  if(expr.empty())
    return true;

  // Strip balanced outer parentheses.
  while(expr.size() >= 2 && expr.front() == '(' && expr.back() == ')') {
    int depth = 0;
    bool balanced = true;
    for(size_t i = 0; i + 1 < expr.size(); ++i) {
      if(expr[i] == '(') ++depth;
      else if(expr[i] == ')') --depth;
      if(depth == 0) {
        balanced = false;
        break;
        }
      }
    if(!balanced)
      break;
    expr = trimView(expr.substr(1, expr.size() - 2));
    }

  // Split top-level '||'.
  {
    int depth = 0;
    for(size_t i = 0; i + 1 < expr.size(); ++i) {
      if(expr[i] == '(') ++depth;
      else if(expr[i] == ')') --depth;
      else if(depth == 0 && expr[i] == '|' && expr[i + 1] == '|') {
        return evalVisibleExpr(ctx, expr.substr(0, i), inGame) ||
               evalVisibleExpr(ctx, expr.substr(i + 2), inGame);
        }
      }
  }

  // Split top-level '&&'.
  {
    int depth = 0;
    for(size_t i = 0; i + 1 < expr.size(); ++i) {
      if(expr[i] == '(') ++depth;
      else if(expr[i] == ')') --depth;
      else if(depth == 0 && expr[i] == '&' && expr[i + 1] == '&') {
        return evalVisibleExpr(ctx, expr.substr(0, i), inGame) &&
               evalVisibleExpr(ctx, expr.substr(i + 2), inGame);
        }
      }
  }

  if(expr.front() == '!')
    return !evalVisibleExpr(ctx, expr.substr(1), inGame);

  return evalVisibleAtom(ctx, expr, inGame);
  }

int resolveChoiceIndex(const ModUiRenderer::PaintContext& ctx, const modkit::UiNode& node,
                       const std::vector<modkit::UiOptionItem>& opts) {
  if(opts.empty())
    return 0;
  int32_t idx = -1;
  if(!node.bind.empty() && ctx.resolver != nullptr) {
    if(ctx.resolver->getInt && ctx.resolver->getInt(node.bind, idx))
      return std::clamp(int(idx), 0, int(opts.size()) - 1);
    if(ctx.resolver->getString) {
      std::string sv;
      if(ctx.resolver->getString(node.bind, sv)) {
        for(size_t i = 0; i < opts.size(); ++i) {
          if(opts[i].id == sv || opts[i].label == sv)
            return int(i);
          }
        char* endp = nullptr;
        const long parsed = std::strtol(sv.c_str(), &endp, 10);
        if(endp != sv.c_str() && *endp == '\0')
          return std::clamp(int(parsed), 0, int(opts.size()) - 1);
        }
      }
    }
  if(!node.selected.empty()) {
    for(size_t i = 0; i < opts.size(); ++i) {
      if(opts[i].id == node.selected || opts[i].label == node.selected)
        return int(i);
      }
    }
  if(std::isfinite(node.numValue) && node.numValue != 0.f)
    return std::clamp(int(std::lround(node.numValue)), 0, int(opts.size()) - 1);
  if(!node.onChange.empty() && !node.onChgAction.empty() && Settings::exists()) {
    const int sv = Settings::getI(node.onChange, node.onChgAction);
    return std::clamp(sv, 0, int(opts.size()) - 1);
    }
  return 0;
  }

std::string resolveKeyBindText(const ModUiRenderer::PaintContext& ctx, const modkit::UiNode& node) {
  if(!node.id.empty() && ctx.editingInputId == node.id)
    return "_";
  if(!node.bind.empty() && ctx.resolver != nullptr && ctx.resolver->getString) {
    std::string out;
    if(ctx.resolver->getString(node.bind, out))
      return out.empty() ? std::string("---") : out;
    }
  if(!node.onChange.empty() && !node.onChgAction.empty() && Settings::exists()) {
    const auto keys = Settings::getS(node.onChange, node.onChgAction);
    const std::string formatted(std::string_view(KeyCodec::keysStr(keys)));
    return formatted.empty() ? std::string("---") : formatted;
    }
  const std::string resolved = ModUiRenderer::resolveNodeText(ctx, node, node.value);
  return resolved.empty() ? std::string("---") : resolved;
  }

} // namespace

std::string_view ModUiRenderer::defaultLocale() noexcept {
  if(Settings::exists()) {
    const int lang = Settings::getI("GAME", "language");
    switch(lang) {
      case 0: return "en";
      case 1: return "de";
      case 2: return "pl";
      case 3: return "ru";
      case 4: return "fr";
      case 5: return "es";
      case 6: return "it";
      case 7: return "cz";
      default: break;
      }
    }
  if(const auto* catalog = baseNativeCatalog()) {
    if(catalog->profile == &NativeBaseCatalog::polish)
      return "pl";
    return "ru";
    }
  return "default";
  }

const modkit::UiThemeDef* ModUiRenderer::resolveTheme(const modkit::ContentRegistry* registry,
                                                      std::string_view ownerMod,
                                                      std::string_view role,
                                                      std::string_view overrideId) noexcept {
  if(registry == nullptr)
    return nullptr;
  auto tryId = [&](std::string_view id) -> const modkit::UiThemeDef* {
    if(id.empty())
      return nullptr;
    const auto* t = registry->findUiTheme(id);
    return (t != nullptr && !t->disabled) ? t : nullptr;
    };
  if(const auto* t = tryId(overrideId))
    return t;
  if(!ownerMod.empty()) {
    if(!role.empty()) {
      if(const auto* t = tryId(std::string(ownerMod) + ":" + std::string(role)))
        return t;
      }
    if(const auto* t = tryId(std::string(ownerMod) + ":default"))
      return t;
    }
  if(!role.empty()) {
    if(const auto* t = tryId("gothic:" + std::string(role)))
      return t;
    }
  return tryId("gothic:default");
  }

const GthFont& ModUiRenderer::resolveFont(const modkit::UiThemeDef* theme, std::string_view nodeFont,
                                          int fontType, float scale) {
  const auto ft = Resources::FontType(fontType);
  if(!nodeFont.empty())
    return Resources::font(nodeFont, ft, scale);
  if(theme != nullptr) {
    std::string_view themeFont;
    switch(ft) {
      case Resources::FontType::Normal:
        themeFont = theme->fontNormal;
        break;
      case Resources::FontType::Hi:
      case Resources::FontType::Yellow:
        themeFont = !theme->fontHighlight.empty() ? theme->fontHighlight : theme->fontNormal;
        break;
      case Resources::FontType::Disabled:
        themeFont = !theme->fontDisabled.empty() ? theme->fontDisabled : theme->fontNormal;
        break;
      case Resources::FontType::Red:
        themeFont = !theme->fontRed.empty() ? theme->fontRed : theme->fontNormal;
        break;
      }
    if(!themeFont.empty())
      return Resources::font(themeFont, ft, scale);
    }
  return Resources::font(ft, scale);
  }

Color ModUiRenderer::resolveAccentColor(const modkit::UiThemeDef* theme, modkit::PanelTone tone, float alpha) {
  if(theme != nullptr && tone == modkit::PanelTone::Accent)
    return toTempestColor(theme->accentColor, alpha * theme->opacity);
  if(theme != nullptr && tone == modkit::PanelTone::Warn)
    return toTempestColor(theme->dangerColor, alpha * theme->opacity);
  const float op = (theme != nullptr) ? theme->opacity : 1.f;
  const float a  = alpha * op;
  switch(tone) {
    case modkit::PanelTone::Accent: return Color(0.88f, 0.56f, 0.18f, a);
    case modkit::PanelTone::Good:   return Color(0.38f, 0.72f, 0.30f, a);
    case modkit::PanelTone::Warn:   return Color(0.82f, 0.24f, 0.18f, a);
    case modkit::PanelTone::Muted:  return Color(0.48f, 0.50f, 0.54f, a);
    case modkit::PanelTone::Normal: return Color(0.76f, 0.60f, 0.28f, a);
    }
  return Color(0.76f, 0.60f, 0.28f, a);
  }

Color ModUiRenderer::resolveDangerColor(const modkit::UiThemeDef* theme, float alpha) {
  if(theme != nullptr)
    return toTempestColor(theme->dangerColor, alpha * theme->opacity);
  return Color(0.82f, 0.24f, 0.18f, alpha);
  }

Color ModUiRenderer::resolveTextColor(const modkit::UiThemeDef* theme, float alpha) {
  if(theme != nullptr)
    return toTempestColor(theme->textColor, alpha * theme->opacity);
  return Color(0.94f, 0.92f, 0.85f, alpha);
  }

std::string ModUiRenderer::resolveLocalizedText(std::string_view raw,
                                                const modkit::ContentRegistry* registry,
                                                std::string_view locale) {
  if(raw.empty())
    return {};
  const std::string_view effLocale = locale.empty() ? defaultLocale() : locale;

  if(raw.starts_with("@strings:")) {
    const std::string_view id = raw.substr(9);
    if(registry != nullptr && !id.empty()) {
      if(std::string found = lookupRegistryString(*registry, id, effLocale); !found.empty())
        return found;
      }
    return std::string(raw);
    }

  if(raw.size() > 1 && raw.front() == '$') {
    const std::string_view tok = raw.substr(1);
    if(registry != nullptr) {
      const std::string lower = toLowerAscii(tok);
      if(std::string found = lookupRegistryString(*registry, lower, effLocale); !found.empty())
        return found;
      if(std::string found = lookupRegistryString(*registry, "gothic:menu." + lower, effLocale); !found.empty())
        return found;
      if(std::string found = lookupRegistryString(*registry, "gothic:const." + lower, effLocale); !found.empty())
        return found;
      }
    }

  return std::string(raw);
  }

std::string ModUiRenderer::resolveNodeText(const PaintContext& ctx, const modkit::UiNode& node,
                                           std::string_view fallbackRaw) {
  if(!node.bind.empty() && ctx.resolver != nullptr && ctx.resolver->getString) {
    std::string bound;
    if(ctx.resolver->getString(node.bind, bound))
      return resolveLocalizedText(bound, ctx.registry, ctx.locale);
    }
  if(!fallbackRaw.empty() && fallbackRaw.front() == '$' &&
     ctx.resolver != nullptr && ctx.resolver->getString) {
    std::string bound;
    if(ctx.resolver->getString(fallbackRaw, bound))
      return bound;
    }
  return resolveLocalizedText(fallbackRaw, ctx.registry, ctx.locale);
  }

bool ModUiRenderer::evaluateVisibleWhen(const PaintContext& ctx, const modkit::UiNode& node) {
  const bool inGame = (ctx.inGameOverride >= 0) ? (ctx.inGameOverride > 0) : Gothic::inst().isInGameAndAlive();

  if((node.flags & modkit::UiNodeFlag::OnlyIngame) != 0 && !inGame)
    return false;
  if((node.flags & modkit::UiNodeFlag::OnlyOutgame) != 0 && inGame)
    return false;
  if((node.flags & modkit::UiNodeFlag::HideIfOptionSet) != 0 &&
     !node.hideOptionSection.empty() && !node.hideOption.empty() && Settings::exists()) {
    if(Settings::getI(node.hideOptionSection, node.hideOption) == node.hideOnValue)
      return false;
    }

  if(node.visibleWhen.empty())
    return true;
  if(ctx.resolver != nullptr && ctx.resolver->evalCondition) {
    bool res = true;
    if(ctx.resolver->evalCondition(node.visibleWhen, res))
      return res;
    }
  return evalVisibleExpr(ctx, node.visibleWhen, inGame);
  }

void ModUiRenderer::parseChoiceBox(std::string_view raw, std::string& outLabel,
                                   std::vector<modkit::UiOptionItem>& outOptions) {
  outLabel.clear();
  outOptions.clear();
  if(raw.empty())
    return;

  std::string_view optsPart = raw;
  const size_t hashPos = raw.find('#');
  if(hashPos != std::string_view::npos) {
    outLabel = std::string(raw.substr(0, hashPos));
    optsPart = raw.substr(hashPos + 1);
    } else if(raw.find('|') == std::string_view::npos) {
    outLabel = std::string(raw);
    return;
    }

  if(optsPart.empty())
    return;

  size_t pos = 0;
  size_t idx = 0;
  while(pos <= optsPart.size()) {
    size_t bar = optsPart.find('|', pos);
    if(bar == std::string_view::npos)
      bar = optsPart.size();
    modkit::UiOptionItem opt;
    opt.id    = std::to_string(idx);
    opt.label = std::string(optsPart.substr(pos, bar - pos));
    outOptions.push_back(std::move(opt));
    ++idx;
    if(bar == optsPart.size())
      break;
    pos = bar + 1;
    }
  }

Tempest::Rect ModUiRenderer::resolveRect(const modkit::UiRectSpec& rect,
                                         int parentX, int parentY, int parentW, int parentH, float scale) {
  const int pw = std::max(0, parentW);
  const int ph = std::max(0, parentH);
  const float safeScale = (std::isfinite(scale) && scale > 0.f) ? scale : 1.f;

  modkit::UiCoordMode mode = rect.coordMode;
  if(mode == modkit::UiCoordMode::Auto) {
    if(!rect.hasRect)
      return Tempest::Rect(parentX, parentY, pw, ph);
    if(rect.x >= 0.f && rect.y >= 0.f && rect.x <= 1.f && rect.y <= 1.f &&
       rect.w >= 0.f && rect.w <= 1.f && rect.h >= 0.f && rect.h <= 1.f &&
       (rect.w > 0.f || rect.h > 0.f))
      mode = modkit::UiCoordMode::Normalized;
    else
      mode = modkit::UiCoordMode::LogicalPx;
    }

  int rx = parentX;
  int ry = parentY;
  int rw = pw;
  int rh = ph;

  switch(mode) {
    case modkit::UiCoordMode::Normalized: {
      const int ox = int(std::lround(rect.x * float(pw)));
      const int oy = int(std::lround(rect.y * float(ph)));
      rw = (rect.w > 0.f) ? int(std::lround(rect.w * float(pw))) : std::max(0, pw - ox);
      rh = (rect.h > 0.f) ? int(std::lround(rect.h * float(ph))) : std::max(0, ph - oy);
      rx = rect.alignCenter ? (parentX + (pw - rw) / 2) : (parentX + ox);
      ry = rect.alignCenter ? (parentY + (ph - rh) / 2) : (parentY + oy);
      break;
      }
    case modkit::UiCoordMode::Gothic8192: {
      const float dimRefW = rect.dontScaleDim ? (640.f * safeScale) : float(pw);
      const float dimRefH = rect.dontScaleDim ? (480.f * safeScale) : float(ph);
      const float posRefW = rect.dontScalePos ? float(pw) : (rect.dontScaleDim ? (640.f * safeScale) : float(pw));
      const float posRefH = rect.dontScalePos ? float(ph) : (rect.dontScaleDim ? (480.f * safeScale) : float(ph));
      const int ox = int(std::lround((rect.x / 8192.f) * posRefW));
      const int oy = int(std::lround((rect.y / 8192.f) * posRefH));
      rw = (rect.w > 0.f)
          ? int(std::lround((rect.w / 8192.f) * dimRefW))
          : ((rect.w < 0.f) ? int(std::lround(dimRefW)) : std::max(0, pw - ox));
      rh = (rect.h > 0.f)
          ? int(std::lround((rect.h / 8192.f) * dimRefH))
          : ((rect.h < 0.f) ? int(std::lround((750.f / 8192.f) * dimRefH)) : std::max(0, ph - oy));
      rx = rect.alignCenter ? (parentX + (pw - rw) / 2) : (parentX + ox);
      ry = rect.alignCenter ? (parentY + (ph - rh) / 2) : (parentY + oy);
      break;
      }
    case modkit::UiCoordMode::LogicalPx: {
      const float pScale = rect.dontScalePos ? 1.f : safeScale;
      const float dScale = rect.dontScaleDim ? 1.f : safeScale;
      const int ox = int(std::lround(rect.x * pScale));
      const int oy = int(std::lround(rect.y * pScale));
      rw = (rect.w > 0.f) ? int(std::lround(rect.w * dScale)) : std::max(0, pw - ox);
      rh = (rect.h > 0.f) ? int(std::lround(rect.h * dScale)) : std::max(0, ph - oy);
      rx = rect.alignCenter ? (parentX + (pw - rw) / 2) : (parentX + ox);
      ry = rect.alignCenter ? (parentY + (ph - rh) / 2) : (parentY + oy);
      break;
      }
    case modkit::UiCoordMode::Auto:
      break;
    }

  return Tempest::Rect(rx, ry, std::max(0, rw), std::max(0, rh));
  }

Tempest::Rect ModUiRenderer::resolveNodeRect(const modkit::UiNode& node,
                                             int parentX, int parentY, int parentW, int parentH, float scale) {
  modkit::UiRectSpec spec = node.rect;
  if((node.flags & modkit::UiNodeFlag::DontScaleDimension) != 0)
    spec.dontScaleDim = true;
  if((node.flags & modkit::UiNodeFlag::DontScalePosition) != 0)
    spec.dontScalePos = true;
  if((node.flags & modkit::UiNodeFlag::AlignCenter) != 0)
    spec.alignCenter = true;
  return resolveRect(spec, parentX, parentY, parentW, parentH, scale);
  }

void ModUiRenderer::paintScreen(PaintContext& ctx, const modkit::UiScreenDef& screen,
                                int x, int y, int w, int h) {
  if(screen.disabled || w <= 0 || h <= 0)
    return;

  PaintContext localCtx = ctx;
  if(localCtx.theme != nullptr && localCtx.theme->disabled)
    localCtx.theme = nullptr;
  if(localCtx.theme == nullptr && localCtx.registry != nullptr) {
    const modkit::UiThemeDef* found =
        resolveTheme(localCtx.registry, screen.ownerMod, "", screen.themeId);
    if(found != nullptr && !found->disabled)
      localCtx.theme = found;
    }

  modkit::UiRectSpec bounds = screen.bounds;
  if((screen.flags & modkit::UiNodeFlag::DontScaleDimension) != 0)
    bounds.dontScaleDim = true;
  if((screen.flags & modkit::UiNodeFlag::DontScalePosition) != 0)
    bounds.dontScalePos = true;
  if((screen.flags & modkit::UiNodeFlag::AlignCenter) != 0)
    bounds.alignCenter = true;

  const Tempest::Rect sRect = (bounds.hasRect || bounds.coordMode != modkit::UiCoordMode::Auto)
      ? resolveRect(bounds, x, y, w, h, localCtx.scale)
      : Tempest::Rect(x, y, w, h);
  if(sRect.w <= 0 || sRect.h <= 0)
    return;

  Painter& p = localCtx.painter;
  if(localCtx.drawPass != DrawPass::Front &&
     (screen.flags & modkit::UiNodeFlag::Transparent) == 0 &&
     !screen.backTex.empty()) {
    const Texture2d* backTex = nullptr;
    if(localCtx.resolver != nullptr && localCtx.resolver->getTexture)
      backTex = localCtx.resolver->getTexture(screen.backTex);
    if(backTex == nullptr)
      backTex = Resources::loadTexture(screen.backTex);
    if(backTex != nullptr && !backTex->isEmpty()) {
      p.setBrush(*backTex);
      p.drawRect(sRect.x, sRect.y, sRect.w, sRect.h, 0, 0, backTex->w(), backTex->h());
      } else {
      const float alpha = (float(std::clamp(screen.alpha, 0, 255)) / 255.f) *
                          (localCtx.theme != nullptr ? localCtx.theme->opacity : 1.f);
      p.setBrush(Brush(Color(0.05f, 0.04f, 0.03f, 0.85f * alpha), Painter::Alpha));
      p.drawRect(sRect.x, sRect.y, sRect.w, sRect.h);
      }
    }

  const int clipTop = sRect.y;
  const int clipBot = sRect.y + sRect.h;

  const int pad = (localCtx.theme != nullptr) ? spx(localCtx.theme->padding, localCtx.scale) : int(12 * localCtx.scale);
  const int gap = (localCtx.theme != nullptr && localCtx.theme->gap >= 0)
      ? spx(localCtx.theme->gap, localCtx.scale)
      : int(8 * localCtx.scale);
  int autoCursorY = sRect.y + pad;

  std::vector<modkit::UiNode> autoBatch;
  const auto flushAutoBatch = [&]() {
    if(autoBatch.empty())
      return;
    const int innerW = std::max(1, sRect.w - pad * 2);
    paintList(localCtx, autoBatch, sRect.x + pad, autoCursorY, innerW, clipTop, clipBot, gap);
    const int batchH = measureList(autoBatch, innerW, localCtx.scale, localCtx.compact, gap,
                                   localCtx.theme, localCtx.registry, localCtx.locale);
    autoCursorY += batchH + gap;
    autoBatch.clear();
    };

  for(const auto& node : screen.root) {
    if(!evaluateVisibleWhen(localCtx, node))
      continue;
    if(node.rect.hasRect || node.rect.coordMode != modkit::UiCoordMode::Auto) {
      flushAutoBatch();
      const Tempest::Rect nr = resolveNodeRect(node, sRect.x, sRect.y, sRect.w, sRect.h, localCtx.scale);
      if(nr.w > 0 && nr.h > 0)
        paintNode(localCtx, node, nr.x, nr.y, nr.w, nr.h, clipTop, clipBot);
      } else {
      autoBatch.push_back(node);
      }
    }
  flushAutoBatch();
  }

int ModUiRenderer::measureSystemNode(const modkit::UiNode& node, int availW, float scale, bool compact,
                                     const modkit::UiThemeDef* theme,
                                     const modkit::ContentRegistry* registry,
                                     std::string_view locale) {
  (void)registry;
  (void)locale;
  const auto& fNorm = resolveFont(theme, node.font, int(Resources::FontType::Normal), scale);
  const int lineH = std::max(int(fNorm.pixelSize()) + int((compact ? 6 : 8) * scale),
                             int((compact ? 20 : 24) * scale));

  switch(node.kind) {
    case modkit::UiNodeKind::ChoiceBox:
    case modkit::UiNodeKind::KeyBind:
      return std::max(int(fNorm.pixelSize()) + int(10 * scale), int(28 * scale));

    case modkit::UiNodeKind::ItemGrid: {
      const int cols = std::max(1, node.columns > 0 ? int(node.columns) : 5);
      const int defCell = Settings::exists() ? Settings::options().inventoryCellSize : 70;
      const int cellPx = spx(node.slotSize > 0 ? node.slotSize : defCell, scale);
      const int gap = std::max(2, int(4 * scale));
      const int count = std::max(cols, int(node.options.size()));
      const int rows = std::max(1, (count + cols - 1) / cols);
      const int fitCell = (availW > 0 && cols * cellPx > availW)
          ? std::max(int(24 * scale), (availW - gap * (cols - 1)) / cols)
          : cellPx;
      return rows * fitCell + std::max(0, rows - 1) * gap;
      }

    case modkit::UiNodeKind::SaveSlotList: {
      const int rowH = std::max(int(fNorm.pixelSize()) + int(12 * scale), int(32 * scale));
      const int rows = std::max(1, std::min(int(node.maxVisible), std::max(1, int(node.options.size()))));
      return int(8 * scale) + rows * rowH;
      }

    case modkit::UiNodeKind::DialogChoices: {
      const int rowH = std::max(int(fNorm.pixelSize()) + int(8 * scale), int(24 * scale));
      const int rows = std::max(1, std::min(int(node.maxVisible), std::max(1, int(node.options.size()))));
      return int(8 * scale) + rows * rowH;
      }

    case modkit::UiNodeKind::DocumentView: {
      const int h = (node.height > 0) ? spx(node.height, scale) : int(360 * scale);
      return std::max(lineH * 3, h);
      }

    default:
      return lineH;
    }
  }

void ModUiRenderer::paintSystemNode(PaintContext& ctx, const modkit::UiNode& node,
                                    int x, int y, int w, int h, int clipTop, int clipBottom) {
  if(y + h <= clipTop || y >= clipBottom)
    return;

  if(ctx.hooks != nullptr && ctx.hooks->paintCustomNode &&
     ctx.hooks->paintCustomNode(ctx, node, x, y, w, h))
    return;

  Painter&    p     = ctx.painter;
  const float scale = ctx.scale;
  const auto& fNorm = resolveFont(ctx.theme, node.font, int(Resources::FontType::Normal), scale);
  const auto& fHi   = resolveFont(ctx.theme, node.font, int(Resources::FontType::Hi),     scale);
  const auto& fRed  = resolveFont(ctx.theme, node.font, int(Resources::FontType::Red),    scale);
  const int   ruleH = std::max(1, int(scale));
  const bool  isEn  = node.enabled && ((node.flags & modkit::UiNodeFlag::Disabled) == 0);
  const bool  sel   = !node.id.empty() && ctx.selectedControlId == node.id;
  const bool  hov   = !node.id.empty() && ctx.hoveredControlId  == node.id;

  switch(node.kind) {
    case modkit::UiNodeKind::ChoiceBox: {
      if(ctx.drawPass == DrawPass::Front)
        break;
      const std::string rawEnum = !node.choiceText.empty()
          ? resolveLocalizedText(node.choiceText, ctx.registry, ctx.locale)
          : resolveLocalizedText(node.text, ctx.registry, ctx.locale);

      std::string parsedLbl;
      std::vector<modkit::UiOptionItem> opts;
      parseChoiceBox(rawEnum, parsedLbl, opts);

      if(opts.empty() && !node.options.empty())
        opts = node.options;
      if(!node.bind.empty() && ctx.resolver != nullptr && ctx.resolver->getOptions) {
        std::vector<modkit::UiOptionItem> dynOpts;
        if(ctx.resolver->getOptions(node.bind, dynOpts) && !dynOpts.empty())
          opts = std::move(dynOpts);
        }

      for(auto& opt : opts)
        opt.label = resolveLocalizedText(opt.label, ctx.registry, ctx.locale);

      const std::string lbl = !node.label.empty()
          ? resolveLocalizedText(node.label, ctx.registry, ctx.locale)
          : resolveLocalizedText(parsedLbl, ctx.registry, ctx.locale);

      const int curIdx = resolveChoiceIndex(ctx, node, opts);
      const std::string curOptId = (!opts.empty()) ? opts[size_t(curIdx)].id : std::string{};
      const std::string curOptLbl = (!opts.empty()) ? opts[size_t(curIdx)].label : std::string{};

      if((node.flags & modkit::UiNodeFlag::Transparent) == 0) {
        if(sel || hov) {
          p.setBrush(Brush(Color(0.24f, 0.18f, 0.10f, sel ? 0.48f : 0.30f), Painter::Alpha));
          p.drawRect(x, y, w, h);
          if(sel) {
            p.setBrush(Brush(resolveAccentColor(ctx.theme, node.tone, 0.92f), Painter::Alpha));
            p.drawRect(x, y, std::max(2, int(3 * scale)), h);
            }
          } else {
          p.setBrush(Brush(Color(0.08f, 0.06f, 0.045f, 0.42f), Painter::Alpha));
          p.drawRect(x, y, w, h);
          }
        drawFrame(p, x, y, w, h, ruleH,
                  sel ? resolveAccentColor(ctx.theme, node.tone, 0.72f)
                      : Color(0.62f, 0.50f, 0.34f, 0.34f));
        }

      const auto& lf = !isEn ? fRed : (sel || hov ? fHi : fNorm);
      const auto& vf = !isEn ? fRed : fHi;
      const int baseY = y + (h + int(lf.pixelSize())) / 2 - int(1 * scale);
      const std::string valDisplay = opts.size() > 1 ? ("< " + curOptLbl + " >") : curOptLbl;

      if(!lbl.empty() && !valDisplay.empty()) {
        const int maxValW = std::max(int(48 * scale), w / 2);
        const std::string vElided = vf.elideText(valDisplay, maxValW);
        const int vw = vf.textSize(vElided).w;
        const int maxLblW = std::max(int(32 * scale), w - vw - int(18 * scale));
        lf.drawText(p, x + int(6 * scale), baseY, lf.elideText(lbl, maxLblW));
        vf.drawText(p, x + w - vw - int(6 * scale), baseY, vElided);
        } else {
        const std::string single = valDisplay.empty() ? lbl : valDisplay;
        const std::string elided = vf.elideText(single, std::max(1, w - int(12 * scale)));
        const int tw = vf.textSize(elided).w;
        const int tx = (node.flags & modkit::UiNodeFlag::Centered) != 0 || node.align == modkit::UiAlign::Center
            ? (x + std::max(0, (w - tw) / 2))
            : (x + int(6 * scale));
        vf.drawText(p, tx, baseY, elided);
        }

      if(ctx.controlHits != nullptr && !node.id.empty()) {
        ControlHit hit;
        hit.kind    = modkit::UiNodeKind::ChoiceBox;
        hit.id      = node.id;
        hit.subId   = curOptId;
        hit.enabled = isEn;
        hit.minVal  = 0.f;
        hit.maxVal  = float(std::max(0, int(opts.size()) - 1));
        hit.step    = 1.f;
        hit.numVal  = float(curIdx);
        hit.textVal = curOptLbl;
        hit.x = x; hit.y = y; hit.w = w; hit.h = h;
        ctx.controlHits->push_back(std::move(hit));
        }
      break;
      }

    case modkit::UiNodeKind::KeyBind: {
      if(ctx.drawPass == DrawPass::Front)
        break;
      const bool capturing = !node.id.empty() && ctx.editingInputId == node.id;
      if((node.flags & modkit::UiNodeFlag::Transparent) == 0) {
        if(capturing || sel || hov) {
          p.setBrush(Brush(Color(0.26f, 0.20f, 0.10f, (capturing || sel) ? 0.52f : 0.30f), Painter::Alpha));
          p.drawRect(x, y, w, h);
          if(capturing || sel) {
            p.setBrush(Brush(resolveAccentColor(ctx.theme, node.tone, 0.94f), Painter::Alpha));
            p.drawRect(x, y, std::max(2, int(3 * scale)), h);
            }
          } else {
          p.setBrush(Brush(Color(0.08f, 0.06f, 0.045f, 0.42f), Painter::Alpha));
          p.drawRect(x, y, w, h);
          }
        drawFrame(p, x, y, w, h, ruleH,
                  capturing ? Color(0.95f, 0.74f, 0.30f, 0.92f)
                            : (sel ? resolveAccentColor(ctx.theme, node.tone, 0.72f)
                                   : Color(0.62f, 0.50f, 0.34f, 0.34f)));
        }

      const std::string lbl = resolveLocalizedText(!node.label.empty() ? node.label : node.text,
                                                   ctx.registry, ctx.locale);
      const std::string keyTxt = resolveKeyBindText(ctx, node);
      const auto& lf = !isEn ? fRed : (capturing || sel || hov ? fHi : fNorm);
      const auto& kf = !isEn ? fRed : fHi;
      const int baseY = y + (h + int(lf.pixelSize())) / 2 - int(1 * scale);

      if(!lbl.empty()) {
        const int maxKeyW = std::max(int(48 * scale), w / 2);
        const std::string kElided = kf.elideText(keyTxt, maxKeyW);
        const int kw = kf.textSize(kElided).w;
        const int maxLblW = std::max(int(32 * scale), w - kw - int(18 * scale));
        lf.drawText(p, x + int(6 * scale), baseY, lf.elideText(lbl, maxLblW));
        kf.drawText(p, x + w - kw - int(6 * scale), baseY, kElided);
        } else {
        const std::string kElided = kf.elideText(keyTxt, std::max(1, w - int(12 * scale)));
        const int kw = kf.textSize(kElided).w;
        kf.drawText(p, x + (w - kw) / 2, baseY, kElided);
        }

      if(ctx.controlHits != nullptr && !node.id.empty()) {
        ControlHit hit;
        hit.kind    = modkit::UiNodeKind::KeyBind;
        hit.id      = node.id;
        hit.subId   = node.onChgAction;
        hit.enabled = isEn;
        hit.textVal = keyTxt;
        hit.x = x; hit.y = y; hit.w = w; hit.h = h;
        ctx.controlHits->push_back(std::move(hit));
        }
      break;
      }

    case modkit::UiNodeKind::ItemGrid: {
      ItemGridInfo info;
      info.columns = node.columns > 0 ? node.columns : 5;
      const std::string sourceKey = !node.gridSource.empty() ? node.gridSource : node.bind;
      if(ctx.resolver != nullptr && ctx.resolver->getItemGrid && !sourceKey.empty()) {
        ctx.resolver->getItemGrid(sourceKey, info);
        } else {
        info.totalSlots = int32_t(node.options.size());
        info.slots.reserve(node.options.size());
        for(size_t i = 0; i < node.options.size(); ++i) {
          ItemGridSlotData s;
          s.slotIndex = int32_t(i);
          s.itemId    = node.options[i].id;
          s.label     = node.options[i].label;
          s.enabled   = node.options[i].enabled;
          s.selected  = (node.options[i].id == node.selected);
          info.slots.push_back(std::move(s));
          }
        }
      if(!info.active)
        break;

      const int cols = std::max(1, info.columns > 0 ? int(info.columns) : (node.columns > 0 ? int(node.columns) : 5));
      const int defCell = Settings::exists() ? Settings::options().inventoryCellSize : 70;
      int cellPx = spx(node.slotSize > 0 ? node.slotSize : defCell, scale);
      const int gap = (node.gap >= 0) ? spx(node.gap, scale) : std::max(1, int(4 * scale));
      if(cols * cellPx + (cols - 1) * gap > w && w > 0)
        cellPx = std::max(int(20 * scale), (w - (cols - 1) * gap) / cols);

      const int visRows = (info.rows > 0)
          ? int(info.rows)
          : std::max(1, (h + gap) / std::max(1, cellPx + gap));
      const int totalItemCount = std::max(int(info.totalSlots), int(info.slots.size()));
      const int totalRows = std::max(visRows, (totalItemCount + cols - 1) / cols);
      const int maxScroll = std::max(0, totalRows - visRows);

      int scrollRow = info.scrollRow;
      if(ctx.listScrolls != nullptr && !node.id.empty()) {
        if(auto it = ctx.listScrolls->find(node.id); it != ctx.listScrolls->end())
          scrollRow = it->second;
        }
      scrollRow = std::clamp(scrollRow, 0, maxScroll);

      if(ctx.listBounds != nullptr && !node.id.empty() && ctx.drawPass != DrawPass::Front)
        ctx.listBounds->push_back(ListBounds{node.id, x, y, w, h, maxScroll});

      const Texture2d* slotBgTex = ctx.slotTex;
      if(slotBgTex == nullptr && ctx.theme != nullptr && !ctx.theme->slotTex.empty())
        slotBgTex = Resources::loadTexture(ctx.theme->slotTex);
      const Texture2d* selBgTex = (ctx.theme != nullptr && !ctx.theme->selectionTex.empty())
          ? Resources::loadTexture(ctx.theme->selectionTex)
          : nullptr;

      for(int r = 0; r < visRows; ++r) {
        const int sy = y + r * (cellPx + gap);
        if(sy + cellPx <= clipTop || sy >= clipBottom)
          continue;
        for(int c = 0; c < cols; ++c) {
          const int sx = x + c * (cellPx + gap);
          const int slotIdx = (scrollRow + r) * cols + c;
          const ItemGridSlotData* slotData = (slotIdx >= 0 && size_t(slotIdx) < info.slots.size())
              ? &info.slots[size_t(slotIdx)]
              : nullptr;

          const bool hookHandled = (ctx.hooks != nullptr && ctx.hooks->paintItemGridSlot)
              ? ctx.hooks->paintItemGridSlot(p, ctx.drawPass, node, slotIdx, sx, sy, cellPx, cellPx)
              : false;

          if(!hookHandled) {
            const std::string subId = std::to_string(slotIdx);
            const bool isSlotSel = (slotData != nullptr && slotData->selected) ||
                                   (info.selectedSlot == slotIdx) ||
                                   (!node.id.empty() && ctx.selectedControlId == node.id &&
                                    ctx.selectedSubId == subId);
            const bool isSlotHov = (!node.id.empty() && ctx.hoveredControlId == node.id &&
                                    ctx.hoveredSubId == subId);

            if(ctx.drawPass == DrawPass::All || ctx.drawPass == DrawPass::Back) {
              if(slotBgTex != nullptr && !slotBgTex->isEmpty()) {
                p.setBrush(*slotBgTex);
                p.drawRect(sx, sy, cellPx, cellPx, 0, 0, slotBgTex->w(), slotBgTex->h());
                } else {
                p.setBrush(Brush(Color(0.06f, 0.05f, 0.04f, 0.78f), Painter::Alpha));
                p.drawRect(sx, sy, cellPx, cellPx);
                drawFrame(p, sx, sy, cellPx, cellPx, ruleH, Color(0.65f, 0.52f, 0.34f, 0.45f));
                }
              if(isSlotSel || isSlotHov) {
                if(selBgTex != nullptr && !selBgTex->isEmpty()) {
                  p.setBrush(*selBgTex);
                  p.drawRect(sx, sy, cellPx, cellPx, 0, 0, selBgTex->w(), selBgTex->h());
                  } else {
                  drawFrame(p, sx, sy, cellPx, cellPx, std::max(2, ruleH),
                            resolveAccentColor(ctx.theme, modkit::PanelTone::Accent, isSlotSel ? 0.95f : 0.65f));
                  }
                }
              }

            if(ctx.drawPass == DrawPass::All && slotData != nullptr) {
              if(slotData->iconTex != nullptr && !slotData->iconTex->isEmpty()) {
                const int pad = std::max(2, int(4 * scale));
                p.setBrush(*slotData->iconTex);
                p.drawRect(sx + pad, sy + pad, std::max(1, cellPx - pad * 2), std::max(1, cellPx - pad * 2),
                           0, 0, slotData->iconTex->w(), slotData->iconTex->h());
                } else if(node.show3dPreview && ctx.previewRenderer != nullptr && !slotData->itemId.empty()) {
                if(auto* world = Gothic::inst().world()) {
                  if(const auto* arch = world->contentRegistry().findItem(slotData->itemId)) {
                    const int inset = std::max(4, int(6 * scale));
                    if(!arch->record.visual.empty() &&
                       Item::drawInventoryRecord(*ctx.previewRenderer, arch->record,
                                                 sx + inset, sy + inset,
                                                 std::max(1, cellPx - inset * 2),
                                                 std::max(1, cellPx - inset * 2),
                                                 node.spin ? ctx.previewSpinDeg : 0.f)) {
                      if(ctx.previewDraws != nullptr)
                        ++(*ctx.previewDraws);
                      }
                    }
                  }
                }
              }

            if((ctx.drawPass == DrawPass::All || ctx.drawPass == DrawPass::Front) && slotData != nullptr) {
              if(slotData->equipped) {
                drawFrame(p, sx + ruleH, sy + ruleH, std::max(1, cellPx - ruleH * 2),
                          std::max(1, cellPx - ruleH * 2), ruleH,
                          resolveAccentColor(ctx.theme, modkit::PanelTone::Good, 0.90f));
                }
              if(slotData->count > 1) {
                const std::string cnt = std::to_string(slotData->count);
                const int cw = fHi.textSize(cnt).w;
                fHi.drawText(p, sx + cellPx - cw - int(4 * scale), sy + cellPx - int(4 * scale), cnt);
                }
              }
            }

          if(ctx.controlHits != nullptr && !node.id.empty() && ctx.drawPass != DrawPass::Front) {
            ControlHit hit;
            hit.kind    = modkit::UiNodeKind::ItemGrid;
            hit.id      = node.id;
            hit.subId   = std::to_string(slotIdx);
            hit.enabled = isEn && (slotData == nullptr || slotData->enabled);
            hit.numVal  = float(slotIdx);
            hit.textVal = (slotData != nullptr) ? slotData->itemId : std::string{};
            hit.x = sx; hit.y = sy; hit.w = cellPx; hit.h = cellPx;
            ctx.controlHits->push_back(std::move(hit));
            }
          }
        }
      break;
      }

    case modkit::UiNodeKind::SaveSlotList: {
      if(ctx.drawPass == DrawPass::Front)
        break;
      std::vector<SaveSlotItem> slots;
      if(ctx.resolver != nullptr && ctx.resolver->getSaveSlots) {
        ctx.resolver->getSaveSlots(node.bind, slots);
        } else {
        for(size_t i = 0; i < node.options.size(); ++i) {
          SaveSlotItem s;
          s.slotId   = int32_t(i);
          s.id       = node.options[i].id;
          s.title    = resolveLocalizedText(node.options[i].label, ctx.registry, ctx.locale);
          s.subtitle = resolveLocalizedText(node.options[i].value, ctx.registry, ctx.locale);
          s.selected = (node.options[i].id == node.selected);
          slots.push_back(std::move(s));
          }
        }

      const int pad  = int(4 * scale);
      const int rowH = std::max(int(fNorm.pixelSize()) + int(12 * scale), int(32 * scale));
      const int vis  = std::max(1, std::min(std::max(1, (h - pad * 2) / rowH),
                                            std::max(1, int(slots.size()))));
      const int maxScr = std::max(0, int(slots.size()) - vis);
      int scr = 0;
      if(ctx.listScrolls != nullptr && !node.id.empty()) {
        if(auto it = ctx.listScrolls->find(node.id); it != ctx.listScrolls->end())
          scr = std::clamp(it->second, 0, maxScr);
        }

      if((node.flags & modkit::UiNodeFlag::Transparent) == 0) {
        p.setBrush(Brush(Color(0.04f, 0.03f, 0.025f, 0.72f), Painter::Alpha));
        p.drawRect(x, y, w, h);
        drawFrame(p, x, y, w, h, ruleH,
                  sel ? resolveAccentColor(ctx.theme, node.tone, 0.75f)
                      : Color(0.68f, 0.54f, 0.34f, 0.45f));
        }

      if(ctx.listBounds != nullptr && !node.id.empty())
        ctx.listBounds->push_back(ListBounds{node.id, x, y, w, h, maxScr});

      const int innerX = x + pad;
      const int innerW = std::max(1, w - pad * 2);
      for(int i = 0; i < vis && (scr + i) < int(slots.size()); ++i) {
        const auto& s = slots[size_t(scr + i)];
        const int ry = y + pad + i * rowH;
        const std::string slotSubId = s.id.empty() ? std::to_string(s.slotId) : s.id;
        const bool isRowSel = s.selected ||
                              (!ctx.selectedSubId.empty() && ctx.selectedControlId == node.id &&
                               ctx.selectedSubId == slotSubId);
        const bool isRowHov = (!node.id.empty() && ctx.hoveredControlId == node.id &&
                               ctx.hoveredSubId == slotSubId);

        if(isRowSel) {
          p.setBrush(Brush(Color(0.32f, 0.23f, 0.10f, 0.65f), Painter::Alpha));
          p.drawRect(innerX, ry, innerW, rowH);
          p.setBrush(Brush(resolveAccentColor(ctx.theme, s.compatible ? modkit::PanelTone::Accent : modkit::PanelTone::Warn, 0.92f),
                           Painter::Alpha));
          p.drawRect(innerX, ry, std::max(2, int(3 * scale)), rowH);
          } else if(isRowHov) {
          p.setBrush(Brush(Color(0.22f, 0.17f, 0.10f, 0.38f), Painter::Alpha));
          p.drawRect(innerX, ry, innerW, rowH);
          }

        int textStartX = innerX + int(8 * scale);
        if(s.thumb != nullptr && !s.thumb->isEmpty()) {
          const int th = std::max(8, rowH - int(6 * scale));
          const int tw = std::min(innerW / 4, int(int64_t(th) * std::max(1, s.thumb->w()) / std::max(1, s.thumb->h())));
          p.setBrush(*s.thumb);
          p.drawRect(textStartX, ry + (rowH - th) / 2, tw, th, 0, 0, s.thumb->w(), s.thumb->h());
          textStartX += tw + int(8 * scale);
          }

        const auto& tf = !s.compatible ? fRed : (isRowSel || isRowHov ? fHi : fNorm);
        const int baseY = ry + (rowH + int(tf.pixelSize())) / 2 - int(1 * scale);
        int maxTitleW = innerX + innerW - textStartX - int(8 * scale);
        if(!s.subtitle.empty()) {
          const auto& sf = !s.compatible ? fRed : fNorm;
          const int sw = std::min(innerW / 2, sf.textSize(s.subtitle).w);
          const std::string subElided = sf.elideText(s.subtitle, sw);
          const int realSw = sf.textSize(subElided).w;
          sf.drawText(p, innerX + innerW - int(8 * scale) - realSw, baseY, subElided);
          maxTitleW = std::max(int(36 * scale), maxTitleW - realSw - int(10 * scale));
          }
        const std::string titleTxt = s.title.empty() ? std::string("---") : s.title;
        tf.drawText(p, textStartX, baseY, tf.elideText(titleTxt, maxTitleW));

        if(ctx.controlHits != nullptr && !node.id.empty()) {
          ControlHit hit;
          hit.kind    = modkit::UiNodeKind::SaveSlotList;
          hit.id      = node.id;
          hit.subId   = slotSubId;
          hit.enabled = isEn;
          hit.numVal  = float(s.slotId);
          hit.textVal = s.title;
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

    case modkit::UiNodeKind::DocumentView: {
      if(ctx.drawPass == DrawPass::Front)
        break;
      DocumentPageData page;
      if(ctx.resolver != nullptr && ctx.resolver->getDocumentPage) {
        ctx.resolver->getDocumentPage(node.bind, page);
        } else {
        page.backTex = node.texture;
        page.text    = resolveNodeText(ctx, node, node.text);
        page.title   = resolveLocalizedText(node.title, ctx.registry, ctx.locale);
        page.font    = node.font;
        page.marginLeft   = node.pad >= 0 ? node.pad : 24;
        page.marginTop    = node.pad >= 0 ? node.pad : 24;
        page.marginRight  = node.pad >= 0 ? node.pad : 24;
        page.marginBottom = node.pad >= 0 ? node.pad : 24;
        }

      const Texture2d* back = nullptr;
      if(!page.backTex.empty()) {
        if(ctx.resolver != nullptr && ctx.resolver->getTexture)
          back = ctx.resolver->getTexture(page.backTex);
        if(back == nullptr)
          back = Resources::loadTexture(page.backTex);
        }
      if(back != nullptr && !back->isEmpty()) {
        p.setBrush(*back);
        p.drawRect(x, y, w, h, 0, 0, back->w(), back->h());
        } else if((node.flags & modkit::UiNodeFlag::Transparent) == 0) {
        p.setBrush(Brush(Color(0.14f, 0.11f, 0.08f, 0.90f), Painter::Alpha));
        p.drawRect(x, y, w, h);
        drawFrame(p, x, y, w, h, ruleH, Color(0.72f, 0.58f, 0.36f, 0.55f));
        }

      const std::string_view docFontName = !page.font.empty() ? std::string_view(page.font) : std::string_view(node.font);
      const auto& df = resolveFont(ctx.theme, docFontName, int(Resources::FontType::Normal), scale);
      const int ml = std::max(0, spx(page.marginLeft, scale));
      const int mt = std::max(0, spx(page.marginTop, scale));
      const int mr = std::max(0, spx(page.marginRight, scale));
      const int mb = std::max(0, spx(page.marginBottom, scale));
      const int ix = x + ml;
      const int iy = y + mt;
      const int iw = std::max(1, w - ml - mr);
      const int ih = std::max(int(df.pixelSize()), h - mt - mb);

      const int linePx   = std::max(1, int(df.pixelSize()));
      const int totalLns = page.text.empty() ? 0 : int(df.lineCount(iw, page.text));
      const int visLns   = std::max(1, ih / linePx);
      const int maxScr   = std::max(0, totalLns - visLns);
      int scr = 0;
      if(ctx.listScrolls != nullptr && !node.id.empty()) {
        if(auto it = ctx.listScrolls->find(node.id); it != ctx.listScrolls->end())
          scr = std::clamp(it->second, 0, maxScr);
        }

      if(ctx.listBounds != nullptr && !node.id.empty())
        ctx.listBounds->push_back(ListBounds{node.id, x, y, w, h, maxScr});

      if(!page.text.empty())
        df.drawText(p, ix, iy + linePx, iw, ih, page.text, AlignLeft, scr);

      if(page.showMarker) {
        const int mx = x + int(std::lround(std::clamp(page.markerNormX, 0.f, 1.f) * float(w)));
        const int my = y + int(std::lround(std::clamp(page.markerNormY, 0.f, 1.f) * float(h)));
        const int r  = std::max(4, int(6 * scale));
        p.setBrush(Brush(resolveDangerColor(ctx.theme, 0.95f), Painter::Alpha));
        p.drawRect(mx - r / 2, my - r / 2, r, r);
        drawFrame(p, mx - r, my - r, r * 2, r * 2, ruleH, Color(1.f, 0.95f, 0.70f, 0.95f));
        }

      if(ctx.controlHits != nullptr && !node.id.empty()) {
        ControlHit hit;
        hit.kind    = modkit::UiNodeKind::DocumentView;
        hit.id      = node.id;
        hit.enabled = isEn;
        hit.x = x; hit.y = y; hit.w = w; hit.h = h;
        ctx.controlHits->push_back(std::move(hit));
        }
      break;
      }

    case modkit::UiNodeKind::DialogChoices: {
      if(ctx.drawPass == DrawPass::Front)
        break;
      std::vector<DialogChoiceItem> choices;
      if(ctx.resolver != nullptr && ctx.resolver->getDialogChoices) {
        ctx.resolver->getDialogChoices(node.bind, choices);
        } else {
        for(size_t i = 0; i < node.options.size(); ++i) {
          DialogChoiceItem c;
          c.index    = i;
          c.id       = node.options[i].id;
          c.text     = resolveLocalizedText(node.options[i].label, ctx.registry, ctx.locale);
          c.enabled  = node.options[i].enabled;
          c.selected = (node.options[i].id == node.selected);
          c.tone     = node.options[i].tone;
          choices.push_back(std::move(c));
          }
        }

      const int pad  = int(6 * scale);
      const int rowH = std::max(int(fNorm.pixelSize()) + int(8 * scale), int(24 * scale));
      const int vis  = std::max(1, std::min(std::max(1, (h - pad * 2) / rowH),
                                            std::max(1, int(choices.size()))));
      const int maxScr = std::max(0, int(choices.size()) - vis);
      int scr = 0;
      if(ctx.listScrolls != nullptr && !node.id.empty()) {
        if(auto it = ctx.listScrolls->find(node.id); it != ctx.listScrolls->end())
          scr = std::clamp(it->second, 0, maxScr);
        }

      if((node.flags & modkit::UiNodeFlag::Transparent) == 0) {
        const Texture2d* dlgTex = (ctx.theme != nullptr && !ctx.theme->panelBackTex.empty())
            ? Resources::loadTexture(ctx.theme->panelBackTex)
            : Resources::loadTexture("DLG_CHOICE.TGA");
        if(dlgTex != nullptr && !dlgTex->isEmpty()) {
          p.setBrush(*dlgTex);
          p.drawRect(x, y, w, h, 0, 0, dlgTex->w(), dlgTex->h());
          } else {
          p.setBrush(Brush(Color(0.04f, 0.03f, 0.025f, 0.78f), Painter::Alpha));
          p.drawRect(x, y, w, h);
          drawFrame(p, x, y, w, h, ruleH, Color(0.72f, 0.58f, 0.36f, 0.50f));
          }
        }

      if(ctx.listBounds != nullptr && !node.id.empty())
        ctx.listBounds->push_back(ListBounds{node.id, x, y, w, h, maxScr});

      const int innerX = x + pad;
      const int innerW = std::max(1, w - pad * 2);
      for(int i = 0; i < vis && (scr + i) < int(choices.size()); ++i) {
        const auto& ch = choices[size_t(scr + i)];
        const int ry = y + pad + i * rowH;
        const std::string cSubId = ch.id.empty() ? std::to_string(ch.index) : ch.id;
        const bool isRowSel = ch.selected ||
                              (!ctx.selectedSubId.empty() && ctx.selectedControlId == node.id &&
                               ctx.selectedSubId == cSubId);
        const bool isRowHov = (!node.id.empty() && ctx.hoveredControlId == node.id &&
                               ctx.hoveredSubId == cSubId);

        if(isRowSel) {
          p.setBrush(Brush(Color(0.32f, 0.23f, 0.10f, 0.55f), Painter::Alpha));
          p.drawRect(innerX, ry, innerW, rowH);
          p.setBrush(Brush(resolveAccentColor(ctx.theme, ch.tone, 0.92f), Painter::Alpha));
          p.drawRect(innerX, ry, std::max(2, int(3 * scale)), rowH);
          } else if(isRowHov && ch.enabled) {
          p.setBrush(Brush(Color(0.22f, 0.17f, 0.10f, 0.35f), Painter::Alpha));
          p.drawRect(innerX, ry, innerW, rowH);
          }

        const auto& cf = !ch.enabled ? fRed : (isRowSel || isRowHov ? fHi : fNorm);
        const int baseY = ry + (rowH + int(cf.pixelSize())) / 2 - int(1 * scale);
        cf.drawText(p, innerX + int(6 * scale), baseY,
                    cf.elideText(ch.text, std::max(1, innerW - int(12 * scale))));

        if(ctx.controlHits != nullptr && !node.id.empty()) {
          ControlHit hit;
          hit.kind    = modkit::UiNodeKind::DialogChoices;
          hit.id      = node.id;
          hit.subId   = cSubId;
          hit.enabled = isEn && ch.enabled;
          hit.numVal  = float(ch.index);
          hit.textVal = ch.text;
          hit.x = innerX; hit.y = ry; hit.w = innerW; hit.h = rowH;
          ctx.controlHits->push_back(std::move(hit));
          }
        }
      break;
      }

    default:
      break;
    }
  }

void ModUiRenderer::paintTabsAndListNode(PaintContext& ctx, const modkit::UiNode& node,
                                         int x, int y, int w, int h, int clipTop, int clipBottom) {
  if(y < clipTop || y + h > clipBottom)
    return;
  Painter&    p     = ctx.painter;
  const float scale = ctx.scale;
  const auto& fNorm = resolveFont(ctx.theme, node.font, int(Resources::FontType::Normal), scale);
  const auto& fHi   = resolveFont(ctx.theme, node.font, int(Resources::FontType::Hi),     scale);
  const auto& fRed  = resolveFont(ctx.theme, node.font, int(Resources::FontType::Red),    scale);
  const int   ruleH = std::max(1, int(scale));
  const bool  isEn  = node.enabled && ((node.flags & modkit::UiNodeFlag::Disabled) == 0);
  const Color accentBase = resolveAccentColor(ctx.theme, node.tone, 0.90f);

  std::vector<modkit::UiOptionItem> dynOpts;
  const auto* optsPtr = &node.options;
  if(!node.bind.empty() && ctx.resolver != nullptr && ctx.resolver->getOptions &&
     ctx.resolver->getOptions(node.bind, dynOpts))
    optsPtr = &dynOpts;

  if(node.kind == modkit::UiNodeKind::Tabs) {
    if(optsPtr->empty())
      return;
    const int n    = int(optsPtr->size());
    const int gap  = int(6 * scale);
    const int tabW = std::max(int(48 * scale), (w - gap * (n - 1)) / n);
    const bool ctrlSel = !node.id.empty() && ctx.selectedControlId == node.id;

    p.setBrush(Brush(Color(0.72f, 0.58f, 0.36f, 0.45f), Painter::Alpha));
    p.drawRect(x, y + h - ruleH, w, ruleH);

    for(int i = 0; i < n; ++i) {
      const auto& opt = (*optsPtr)[size_t(i)];
      const int tx = x + i * (tabW + gap);
      const int tw = (i + 1 == n) ? std::max(tabW, x + w - tx) : tabW;
      const bool isActive = (opt.id == node.selected);
      const bool isHover  = (!node.id.empty() && ctx.hoveredControlId == node.id && ctx.hoveredSubId == opt.id);

      if(isActive) {
        p.setBrush(Brush(Color(0.32f, 0.23f, 0.10f, 0.72f), Painter::Alpha));
        p.drawRect(tx, y, tw, h - ruleH);
        drawFrame(p, tx, y, tw, h, ruleH,
                  ctrlSel ? Color(0.92f, 0.72f, 0.32f, 0.85f) : Color(0.78f, 0.62f, 0.34f, 0.65f));
        p.setBrush(Brush(accentBase, Painter::Alpha));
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
      std::string caption = resolveLocalizedText(opt.label, ctx.registry, ctx.locale);
      if(!opt.badge.empty())
        caption += " (" + resolveLocalizedText(opt.badge, ctx.registry, ctx.locale) + ")";
      caption = tf.elideText(caption, std::max(1, tw - int(12 * scale)));
      const int cw = tf.textSize(caption).w;
      const int baseY = y + (h + int(tf.pixelSize())) / 2 - int(2 * scale);
      tf.drawText(p, tx + (tw - cw) / 2, baseY, caption);

      if(ctx.controlHits != nullptr && !node.id.empty()) {
        ControlHit hit;
        hit.kind    = modkit::UiNodeKind::Tabs;
        hit.id      = node.id;
        hit.subId   = opt.id;
        hit.enabled = isEn && opt.enabled;
        hit.x = tx; hit.y = y; hit.w = tw; hit.h = h;
        ctx.controlHits->push_back(std::move(hit));
        }
      }
    return;
    }

  const int pad  = int(4 * scale);
  const int rowH = std::max(int(fNorm.pixelSize()) + int(8 * scale), int(24 * scale));
  const int vis  = std::max(1, std::min(int(node.maxVisible), std::max(1, int(optsPtr->size()))));
  const int maxScr = std::max(0, int(optsPtr->size()) - vis);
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

  if(optsPtr->empty()) {
    const int baseY = y + (h + int(fNorm.pixelSize())) / 2 - int(1 * scale);
    fNorm.drawText(p, x + int(10 * scale), baseY, "No entries");
    return;
    }

  const int innerX = x + pad;
  const int innerW = std::max(1, w - pad * 2);
  for(int i = 0; i < vis && (scr + i) < int(optsPtr->size()); ++i) {
    const auto& opt = (*optsPtr)[size_t(scr + i)];
    const int ry = y + pad + i * rowH;
    const bool isSelected = (opt.id == node.selected) ||
                            (!ctx.selectedSubId.empty() && ctx.selectedControlId == node.id &&
                             ctx.selectedSubId == opt.id);
    const bool isHovered  = (!node.id.empty() && ctx.hoveredControlId == node.id && ctx.hoveredSubId == opt.id);

    if(isSelected) {
      p.setBrush(Brush(Color(0.32f, 0.23f, 0.10f, 0.60f), Painter::Alpha));
      p.drawRect(innerX, ry, innerW, rowH);
      p.setBrush(Brush(resolveAccentColor(ctx.theme, opt.tone, 0.92f), Painter::Alpha));
      p.drawRect(innerX, ry, std::max(2, int(3 * scale)), rowH);
      } else if(isHovered && opt.enabled) {
      p.setBrush(Brush(Color(0.22f, 0.17f, 0.10f, 0.38f), Painter::Alpha));
      p.drawRect(innerX, ry, innerW, rowH);
      }

    const auto& lf = !opt.enabled ? fRed : (isSelected ? fHi : (opt.tone == modkit::PanelTone::Warn ? fRed : (opt.tone == modkit::PanelTone::Accent || opt.tone == modkit::PanelTone::Good ? fHi : fNorm)));
    const std::string rightTxt = resolveLocalizedText(!opt.value.empty() ? opt.value : opt.badge,
                                                      ctx.registry, ctx.locale);
    const int baseY = ry + (rowH + int(lf.pixelSize())) / 2 - int(1 * scale);
    const int rightPad = int(8 * scale);
    int maxLblW = innerW - int(14 * scale);
    if(!rightTxt.empty()) {
      const auto& rf = !opt.enabled ? fRed : (isSelected ? fHi : fNorm);
      const int rw = std::min(innerW / 2, rf.textSize(rightTxt).w);
      const std::string rElided = rf.elideText(rightTxt, rw);
      const int realRw = rf.textSize(rElided).w;
      rf.drawText(p, innerX + innerW - rightPad - realRw, baseY, rElided);
      maxLblW = std::max(int(36 * scale), innerW - realRw - int(22 * scale));
      }
    const std::string lbl = resolveLocalizedText(opt.label, ctx.registry, ctx.locale);
    lf.drawText(p, innerX + int(8 * scale), baseY, lf.elideText(lbl, maxLblW));

    if(ctx.controlHits != nullptr && !node.id.empty()) {
      ControlHit hit;
      hit.kind    = modkit::UiNodeKind::List;
      hit.id      = node.id;
      hit.subId   = opt.id;
      hit.enabled = isEn && opt.enabled;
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
  }
