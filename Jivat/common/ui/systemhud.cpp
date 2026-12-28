#include "systemhud.h"

#include <Tempest/Application>
#include <Tempest/Brush>
#include <Tempest/Pixmap>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "game/gamerules.h"
#include "game/globaleffects.h"
#include "game/playercontrol.h"
#include "game/gamehost.h"
#include "modkit/contentregistry.h"
#include "resources.h"
#include "settings.h"
#include "ui/crosshair.h"
#include "ui/dialogmenu.h"
#include "ui/moduirenderer.h"
#include "utils/gthfont.h"
#include "utils/string_frm.h"
#include "world/objects/npc.h"
#include "world/world.h"

using namespace Tempest;

namespace {

bool nodeVisibleOnCanvas(const ModUiRenderer::PaintContext& ctx,
                         const std::vector<modkit::UiNode>& nodes,
                         std::string_view bindKey) {
  for(const auto& n : nodes) {
    if(!n.enabled || (n.flags & modkit::UiNodeFlag::Disabled) != 0)
      continue;
    if(!ModUiRenderer::evaluateVisibleWhen(ctx, n))
      continue;
    if(n.bind == bindKey)
      return true;
    if(!n.children.empty() && nodeVisibleOnCanvas(ctx, n.children, bindKey))
      return true;
    }
  return false;
  }

void normalizeCanvasRect(modkit::UiRectSpec& r, float refW, float refH) {
  if(!r.hasRect || r.coordMode != modkit::UiCoordMode::LogicalPx)
    return;
  r.x /= refW;
  r.y /= refH;
  r.w /= refW;
  r.h /= refH;
  r.coordMode = modkit::UiCoordMode::Normalized;
  }

void normalizeCanvasNodes(std::vector<modkit::UiNode>& nodes, float refW, float refH) {
  for(auto& n : nodes) {
    normalizeCanvasRect(n.rect, refW, refH);
    if(!n.children.empty())
      normalizeCanvasNodes(n.children, refW, refH);
    }
  }

// Bake a soft spiral once. Two counter-rotating layers keep animating even
// while the world has no playable camera. No game RNG or asset reads.
Texture2d portalLight() {
  constexpr int extent=192;
  Pixmap pm(extent,extent,TextureFormat::RGBA8);
  auto* dst=reinterpret_cast<uint8_t*>(pm.data());
  for(int y=0;y<extent;++y)
    for(int x=0;x<extent;++x) {
      const float u=(float(x)+0.5f)*(2.f/extent)-1.f;
      const float v=(float(y)+0.5f)*(2.f/extent)-1.f;
      const float r=std::sqrt(u*u+v*v);
      const float a=std::atan2(v,u)+2.6f*r;
      const float w=std::sin(5*a+2.6f*std::sin(3*a+9*r)+std::cos(12*a-6*r));
      const float filaments=0.5f+0.5f*std::cos(23*a+3*w-5*r);
      const float mist=0.42f+0.19f*w+0.09f*filaments+0.16f*std::sin(2*a+13*r);
      const float light=std::clamp(mist*(1.f-r)+0.87f*std::exp(-13.f*r),0.f,1.f);
      *dst++=uint8_t(255*light*light);
      *dst++=uint8_t(255*light);
      *dst++=uint8_t(255*std::sqrt(light));
      *dst++=255;
      }
  return Resources::loadTexturePm(pm);
  }

} // namespace

SystemHud::SystemHud() {
  barBack  = Resources::loadTexture("BAR_BACK.TGA");
  barHp    = Resources::loadTexture("BAR_HEALTH.TGA");
  barMisc  = Resources::loadTexture("BAR_MISC.TGA");
  barMana  = Resources::loadTexture("BAR_MANA.TGA");
  focusImg = Resources::loadTexture("FOCUS_HIGHLIGHT.TGA");
  loadBox  = Resources::loadTexture("PROGRESS.TGA");
  loadVal  = Resources::loadTexture("PROGRESS_BAR.TGA");
  }

void SystemHud::clearBackground() {
  background = Texture2d();
  }

void SystemHud::paintPortal(Painter& p, const Rect& rect, bool inTransit) {
  if(!inTransit && lastTransitFrame==0)
    return;
  // The world clock stops while the destination is built. Keep the same
  // texture and animation phase across the handoff to the arrival world.
  const auto frameTime=Application::tickCount();
  if(inTransit)
    lastTransitFrame=frameTime;
  else if(frameTime-lastTransitFrame>=180) {
    lastTransitFrame=0;
    return;
    }
  if(transitLight.isEmpty())
    transitLight=portalLight();
  const float fade=inTransit ? 1.f : 1.f-float(frameTime-lastTransitFrame)/180.f;
  const float t=float(frameTime%60000)*0.001f;
  const float cx=0.5f*float(rect.w),cy=0.5f*float(rect.h);
  const float radius=std::hypot(cx,cy);
  p.pushState();
  p.setBrush(Color(0.021f,0.015f,0.066f,fade));
  p.drawRect(rect);
  p.translate(rect.w/2,rect.h/2);
  for(int layer=0;layer<2;++layer) {
    p.pushState();
    p.rotate(t*(layer==0 ? 36.f : -24.f));
    const float r=radius*(1.15f+0.15f*std::cos(3.14159265f*t+float(layer)));
    const auto tint=layer==0 ? Color(0.75f,0.94f,1.f,fade) : Color(0.84f,0.56f,0.94f,0.76f*fade);
    p.setBrush(Brush(transitLight,tint,Painter::Add));
    p.drawRect(-r,-r,2*r,2*r,0.f,0.f,float(transitLight.w()),float(transitLight.h()));
    p.popState();
    }
  p.popState();
  }

void SystemHud::paint(Painter& p, const Widget& owner, int w, int h,
                      const PlayerControl& player, DialogMenu& dialogs,
                      bool inventoryActive, double fpsValue) {
  auto* world = GameHost::inst().activeWorld();
  const auto st = GameHost::inst().loadState();

  if(!GameHost::inst().isInGame() && st == GameHost::LoadState::Idle && background.isEmpty()) {
    background = Resources::loadTextureUncached("STARTSCREEN.TGA");
    }

  if(world == nullptr && !background.isEmpty()) {
    p.setBrush(Color(0.0));
    p.drawRect(0, 0, w, h);

    if(st == GameHost::LoadState::Idle) {
      p.setBrush(Brush(background, Painter::NoBlend));
      p.drawRect(0, 0, w, h, 0, 0, background.w(), background.h());
      }
    }

  if(world != nullptr) {
    const bool inTransit=world->teleporting();
    paintPortal(p, Rect(0, 0, w, h), inTransit);
    if(inTransit)
      return;
    world->globalFx()->scrBlend(p, Rect(0, 0, w, h));
    }
  else
    lastTransitFrame=0;

  if(st != GameHost::LoadState::Idle && st != GameHost::LoadState::Finalize) {
    if(st == GameHost::LoadState::Saving) {
      drawSaving(p, owner, w, h);
      } else {
      if(auto* back = GameHost::inst().loadingBanner()) {
        p.setBrush(Brush(*back, Painter::NoBlend));
        p.drawRect(0, 0, w, h, 0, 0, back->w(), back->h());
        }
      if(loadBox != nullptr && !loadBox->isEmpty()) {
        drawLoading(p, int(w * 0.92) - loadBox->w(), int(h * 0.12), loadBox->w(), loadBox->h());
        }
      }
    return;
    }

  const float scale = GameHost::inst().widgetInterfaceScale(&owner);
  const auto* reg   = GameHost::inst().activeUiRegistry();
  const auto* scr   = reg ? reg->findUiScreen("gothic:hud") : nullptr;
  const modkit::UiThemeDef* theme = (scr != nullptr)
      ? ModUiRenderer::resolveTheme(reg, scr->ownerMod, "hud", scr->themeId)
      : ModUiRenderer::resolveTheme(reg, {}, "hud", {});
  const std::string_view locale = ModUiRenderer::defaultLocale();

  const Npc* pl = GameHost::inst().activePlayer();
  const bool isLoadingOrSaving = (st != GameHost::LoadState::Idle && st != GameHost::LoadState::Finalize);
  const bool inGameHud = (!isLoadingOrSaving && world != nullptr && world->view() != nullptr && !GameHost::inst().isHudHidden());
  bool drewDeclarativeFps   = false;
  bool drewDeclarativeClock = false;

  if(isLoadingOrSaving) {
    if(st == GameHost::LoadState::Saving) {
      drawSaving(p, owner, w, h);
      } else {
      if(auto* back = GameHost::inst().loadingBanner()) {
        p.setBrush(Brush(*back, Painter::NoBlend));
        p.drawRect(0, 0, w, h, 0, 0, back->w(), back->h());
        }
      if(loadBox != nullptr && !loadBox->isEmpty()) {
        drawLoading(p, int(w * 0.92) - loadBox->w(), int(h * 0.12), loadBox->w(), loadBox->h());
        }
      }
    } else if(inGameHud) {
    auto& camera = *GameHost::inst().activeCamera();
    auto  vp     = camera.viewProj();
    p.setBrush(Color(1.0));

    drawMsg(p, owner, w, dialogs);

    auto focus = world->validateFocus(player.focus());
    paintFocus(p, owner, w, h, player, dialogs, focus, vp);
    paintCrosshair(p, owner, w, h, player, dialogs, vp);

    if(pl != nullptr && !GameHost::inst().isDesktop()) {
      const auto& opt = Settings::options();
      const int maxHp = std::max(1, pl->attribute(ATR_HITPOINTSMAX));
      const int maxMp = std::max(1, pl->attribute(ATR_MANAMAX));
      const float hp = std::clamp(float(pl->attribute(ATR_HITPOINTS)) / float(maxHp), 0.f, 1.f);
      const float mp = std::clamp(float(pl->attribute(ATR_MANA)) / float(maxMp), 0.f, 1.f);

      const bool showHealthBar = opt.showHealthBar;
      const bool showManaBar   = (opt.showManaBar == 2) ||
                                 (opt.showManaBar == 1 && (pl->weaponState() == WeaponState::Mage || inventoryActive));

      const uint32_t gl = pl->guild();
      const auto&    gv = pl->world().rules().guildVal();
      const float diveMax = (gl < std::size(gv.dive_time)) ? float(gv.dive_time[gl]) : 0.f;
      const float diveCur = float(pl->diveTime()) / 1000.f;
      const bool  showSwimBar = (diveMax > 0.f) &&
                                ((opt.showSwimBar == 2) || (opt.showSwimBar == 1 && pl->isDive()));
      const float diveFrac = (diveMax > 0.f) ? std::clamp((diveMax - diveCur) / diveMax, 0.f, 1.f) : 0.f;

      const auto ws = pl->weaponState();
      const bool melee = (ws == WeaponState::Fist || ws == WeaponState::W1H || ws == WeaponState::W2H);
      const float stamFrac = pl->staminaFraction();
      const bool showStamina = pl->hasStamina() && (melee || stamFrac < 1.f);

      if(scr != nullptr && !scr->disabled) {
        modkit::UiScreenDef renderScreen = *scr;
        if(renderScreen.bounds.coordMode == modkit::UiCoordMode::LogicalPx &&
           renderScreen.bounds.w > 0.f && renderScreen.bounds.h > 0.f) {
          normalizeCanvasNodes(renderScreen.root, renderScreen.bounds.w, renderScreen.bounds.h);
          renderScreen.bounds.x = 0.f;
          renderScreen.bounds.y = 0.f;
          renderScreen.bounds.w = 1.f;
          renderScreen.bounds.h = 1.f;
          renderScreen.bounds.coordMode = modkit::UiCoordMode::Normalized;
          }
        ModUiRenderer::UiDataResolver resolver;
        resolver.getFloat = [&](std::string_view key, float& out) -> bool {
          if(key == "hero.hp" || key == "hud.hp")           { out = hp; return true; }
          if(key == "hero.mana" || key == "hud.mana")       { out = mp; return true; }
          if(key == "hero.stamina" || key == "hud.stamina") { out = stamFrac; return true; }
          if(key == "hero.dive" || key == "hud.swim")       { out = diveFrac; return true; }
          if(key == "gothic.loading_progress")              { out = 0.f; return true; }
          return false;
          };
        resolver.getBool = [&](std::string_view key, bool& out) -> bool {
          if(key == "opt.showHealthBar")     { out = showHealthBar; return true; }
          if(key == "opt.showManaBar")       { out = (opt.showManaBar != 0); return true; }
          if(key == "hero.is_mage_or_inv")   { out = showManaBar; return true; }
          if(key == "opt.showSwimBar")       { out = (opt.showSwimBar != 0); return true; }
          if(key == "hero.is_diving")        { out = showSwimBar; return true; }
          if(key == "hero.has_melee_weapon") { out = showStamina; return true; }
          if(key == "hero.has_focus")        { out = false; return true; } // handled by paintFocus
          if(key == "gothic.show_fps")       { out = GameHost::inst().doFrate(); return true; }
          if(key == "gothic.show_clock")     { out = GameHost::inst().doClock(); return true; }
          if(key == "gothic.is_loading")     { out = false; return true; }
          return false;
          };
        resolver.getString = [&](std::string_view key, std::string& out) -> bool {
          if(key == "hero.focus_name" || key == "hud.focus" || key == "dialog.messages") {
            out.clear();
            return true;
            }
          if(key == "gothic.fps") {
            char fpsT[64] = {};
            std::snprintf(fpsT, sizeof(fpsT), "fps = %.2f", fpsValue);
            out = fpsT;
            return true;
            }
          if(key == "gothic.clock") {
            const auto hour = world->time().hour();
            const auto min  = world->time().minute();
            char clockT[32] = {};
            std::snprintf(clockT, sizeof(clockT), "%d:%d", int(hour), int(min));
            out = clockT;
            return true;
            }
          return false;
          };

        ModUiRenderer::PaintContext ctx{
          p, scale, nullptr, nullptr, 0.f, nullptr, nullptr, nullptr, nullptr,
          {}, {}, {}, {}, {}, false, false, theme, reg, locale, &resolver, nullptr
          };

        const bool hasBackTex = (barBack != nullptr && !barBack->isEmpty());
        const bool hasBackNodes = nodeVisibleOnCanvas(ctx, renderScreen.root, "hud.hp_back") ||
                                  nodeVisibleOnCanvas(ctx, renderScreen.root, "hud.mana_back") ||
                                  nodeVisibleOnCanvas(ctx, renderScreen.root, "hud.swim_back");
        drewDeclarativeFps   = nodeVisibleOnCanvas(ctx, renderScreen.root, "gothic.fps");
        drewDeclarativeClock = nodeVisibleOnCanvas(ctx, renderScreen.root, "gothic.clock");

        auto resolvedTex = [&](std::string_view nodeTex, const Texture2d* fallback) -> const Texture2d* {
          const Texture2d* t = !nodeTex.empty() ? Resources::loadTexture(nodeTex) : nullptr;
          if(t != nullptr && !t->isEmpty())
            return t;
          return (fallback != nullptr && !fallback->isEmpty()) ? fallback : nullptr;
          };

        if((renderScreen.flags & modkit::UiNodeFlag::Transparent) == 0 && !renderScreen.backTex.empty()) {
          if(const Texture2d* scrBack = Resources::loadTexture(renderScreen.backTex);
             scrBack != nullptr && !scrBack->isEmpty()) {
            p.setBrush(*scrBack);
            p.drawRect(0, 0, w, h, 0, 0, scrBack->w(), scrBack->h());
            }
          }

        std::vector<modkit::UiNode> autoBatch;
        const auto flushAutoBatch = [&]() {
          if(autoBatch.empty())
            return;
          const int pad = (theme != nullptr) ? int(float(theme->padding) * scale) : int(12.f * scale);
          ModUiRenderer::paintList(ctx, autoBatch, pad, pad, std::max(1, w - pad * 2), 0, h);
          autoBatch.clear();
          };

        for(const auto& node : renderScreen.root) {
          if(!node.enabled || (node.flags & modkit::UiNodeFlag::Disabled) != 0)
            continue;
          if(!ModUiRenderer::evaluateVisibleWhen(ctx, node))
            continue;
          if(node.bind == "hero.focus_name" || node.bind == "hud.focus" ||
             node.bind == "dialog.messages" || node.bind == "gothic.loading_progress")
            continue;

          if(node.bind == "hud.hp_back" || node.bind == "hud.mana_back" || node.bind == "hud.swim_back") {
            const bool vis = (node.bind == "hud.hp_back")
                ? showHealthBar
                : ((node.bind == "hud.mana_back") ? showManaBar : showSwimBar);
            const Texture2d* bt = !node.texture.empty() ? Resources::loadTexture(node.texture) : nullptr;
            if(!vis || bt == nullptr || bt->isEmpty())
              continue;
            flushAutoBatch();
            const Rect nr = ModUiRenderer::resolveNodeRect(node, 0, 0, w, h, scale);
            if(nr.w > 0 && nr.h > 0)
              ModUiRenderer::paintNode(ctx, node, nr.x, nr.y, nr.w, nr.h, 0, h);
            continue;
            }

          if(node.kind == modkit::UiNodeKind::Bar) {
            bool vis = true;
            float val = 0.f;
            const Texture2d* fill = nullptr;
            Color tint(1, 1, 1, 1);
            float mark = -1.f;
            bool isNativeBar = true;
            if(node.bind == "hero.hp" || node.bind == "hud.hp") {
              vis = showHealthBar;
              val = hp;
              fill = resolvedTex(node.texture, barHp);
              } else if(node.bind == "hero.mana" || node.bind == "hud.mana") {
              vis = showManaBar;
              val = mp;
              fill = resolvedTex(node.texture, barMana);
              } else if(node.bind == "hero.dive" || node.bind == "hud.swim") {
              vis = showSwimBar;
              val = diveFrac;
              fill = resolvedTex(node.texture, barMisc);
              } else if(node.bind == "hero.stamina" || node.bind == "hud.stamina") {
              vis = showStamina;
              val = stamFrac;
              fill = resolvedTex(node.texture, barMisc);
              if(pl->isStaminaExhausted()) {
                tint = Color(.55f, .42f, .32f, 1.f);
                mark = 0.25f;
                }
              } else {
              isNativeBar = false;
              }
            if(isNativeBar) {
              if(!vis)
                continue;
              if(fill != nullptr) {
                flushAutoBatch();
                const Rect nr = ModUiRenderer::resolveNodeRect(node, 0, 0, w, h, scale);
                const Texture2d* back = (hasBackNodes && hasBackTex) ? nullptr : barBack;
                drawBarRect(p, back, fill, nr.x, nr.y, nr.w, nr.h, val, scale, tint, mark);
                continue;
                }
              }
            }

          if(node.rect.hasRect || node.rect.coordMode != modkit::UiCoordMode::Auto) {
            flushAutoBatch();
            const Rect nr = ModUiRenderer::resolveNodeRect(node, 0, 0, w, h, scale);
            if(nr.w > 0 && nr.h > 0)
              ModUiRenderer::paintNode(ctx, node, nr.x, nr.y, nr.w, nr.h, 0, h);
            } else {
            autoBatch.push_back(node);
            }
          }
        flushAutoBatch();
        } else {
        if(showHealthBar)
          drawBar(p, owner, w, barHp, 10, h - 10, hp, AlignLeft | AlignBottom);
        if(showStamina) {
          const int gap = std::max(1, int(2.f * scale));
          const int sy  = h - 10 - (showHealthBar ? barHeight(owner, w) + gap : 0);
          if(pl->isStaminaExhausted())
            drawBar(p, owner, w, barMisc, 10, sy, stamFrac, AlignLeft | AlignBottom, 0.6f,
                    Color(.55f, .42f, .32f, 1.f), .25f);
          else
            drawBar(p, owner, w, barMisc, 10, sy, stamFrac, AlignLeft | AlignBottom, 0.6f);
          }
        if(showManaBar)
          drawBar(p, owner, w, barMana, w - 10, h - 10, mp, AlignRight | AlignBottom);
        if(showSwimBar)
          drawBar(p, owner, w, barMisc, w / 2, h - 10, diveFrac, AlignHCenter | AlignBottom);
        }
      }
    }

  if(!drewDeclarativeFps && GameHost::inst().doFrate() && !GameHost::inst().isDesktop()) {
    char fpsT[64] = {};
    std::snprintf(fpsT, sizeof(fpsT), "fps = %.2f", fpsValue);
    auto& fnt = Resources::font(scale);
    fnt.drawText(p, 5, fnt.pixelSize() + 5, fpsT);
    }

  if(!drewDeclarativeClock && !GameHost::inst().isDesktop() && world != nullptr && GameHost::inst().doClock()) {
    const auto hour = world->time().hour();
    const auto min  = world->time().minute();
    auto& fnt = Resources::font(scale);
    string_frm clockT(int(hour), ":", int(min));
    fnt.drawText(p, w - fnt.textSize(clockT).w - 5, fnt.pixelSize() + 5, clockT);
    }
  }

void SystemHud::paintFocus(Painter& p, const Widget& owner, int w, int h,
                           const PlayerControl& player, const DialogMenu& dialogs,
                           const Focus& focus, const Matrix4x4& vp) {
  if(!focus || dialogs.isActive())
    return;

  const float scale = GameHost::inst().widgetInterfaceScale(&owner);
  auto*       world = GameHost::inst().activeWorld();
  auto*       pl    = world == nullptr ? nullptr : world->player();
  if(pl == nullptr)
    return;

  auto pw  = 1.f;
  auto pos = focus.displayPosition();
  vp.project(pos.x, pos.y, pos.z, pw);
  if(pw <= 0.f)
    return;
  pos /= pw;

  int   ix  = int((0.5f * pos.x + 0.5f) * float(w));
  int   iy  = int((0.5f * pos.y + 0.5f) * float(h));
  auto& fnt = Resources::font(scale);

  auto tsize = fnt.textSize(focus.displayName());
  ix -= tsize.w / 2;
  if(iy < tsize.h)
    iy = tsize.h;
  if(iy > h)
    iy = h;
  fnt.drawText(p, ix, iy, focus.displayName());

  if(focus.npc != nullptr && !focus.npc->isDead()) {
    const int maxHp = std::max(1, focus.npc->attribute(ATR_HITPOINTSMAX));
    float hp = float(focus.npc->attribute(ATR_HITPOINTS)) / float(maxHp);
    drawBar(p, owner, w, barHp, w / 2, 10, hp, AlignHCenter | AlignTop);
    }

  const int foc = Settings::getI("GAME", "highlightMeleeFocus");
  if(focus.npc != nullptr &&
     (foc == 1 || foc == 3) &&
     player.isPressed(KeyCodec::ActionGeneric) &&
     pl->weaponState() != WeaponState::NoWeapon &&
     pl->weaponState() != WeaponState::Fist) {
    auto tr = vp;
    tr.mul(focus.npc->transform());

    const auto b    = focus.npc->bounds();
    const auto bbox = b.bbox;

    Vec3 bx[] = {
      {bbox[0].x, bbox[0].y, bbox[0].z},
      {bbox[1].x, bbox[0].y, bbox[0].z},
      {bbox[1].x, bbox[1].y, bbox[0].z},
      {bbox[0].x, bbox[1].y, bbox[0].z},
      {bbox[0].x, bbox[0].y, bbox[1].z},
      {bbox[1].x, bbox[0].y, bbox[1].z},
      {bbox[1].x, bbox[1].y, bbox[1].z},
      {bbox[0].x, bbox[1].y, bbox[1].z},
      };

    int min[2] = {ix, iy - 20}, max[2] = {ix, iy - 20};
    for(int i = 0; i < 8; ++i) {
      tr.project(bx[i]);
      int x = int((bx[i].x * 0.5f + 0.5f) * float(w));
      int y = int((bx[i].y * 0.5f + 0.5f) * float(h));
      min[0] = std::min(x, min[0]);
      min[1] = std::min(y, min[1]);
      max[0] = std::max(x, max[0]);
      max[1] = std::max(y, max[1]);
      }

    paintFocusBox(p, Rect(min[0], min[1], max[0] - min[0], max[1] - min[1]));
    }
  }

void SystemHud::paintFocusBox(Painter& p, Rect rect) {
  if(focusImg == nullptr)
    return;
  const int w2 = focusImg->w();
  const int h2 = focusImg->h();
  const int w  = w2 / 2;
  const int h  = h2 / 2;

  if(rect.w < w) {
    int dw = w - rect.w;
    rect.x -= dw / 2;
    rect.w += dw;
    }
  if(rect.h < h) {
    int dh = h - rect.h;
    rect.y -= dh / 2;
    rect.h += dh;
    }

  p.setBrush(Brush(*focusImg, Painter::Add));
  p.drawRect(rect.x,              rect.y,              w, h, 0, 0, w,  h);
  p.drawRect(rect.x + rect.w - w, rect.y,              w, h, w, 0, w2, h);
  p.drawRect(rect.x,              rect.y + rect.h - h, w, h, 0, h, w,  h2);
  p.drawRect(rect.x + rect.w - w, rect.y + rect.h - h, w, h, w, h, w2, h2);
  }

void SystemHud::paintCrosshair(Painter& p, const Widget& owner, int w, int h,
                               const PlayerControl& player, const DialogMenu& dialogs,
                               const Matrix4x4& vp) {
  auto* camera = GameHost::inst().activeCamera();
  Vec3  at;
  float spread = 0.f;
  if(camera == nullptr || dialogs.isActive() || !player.crosshair(at, spread))
    return;
  if(player.isCrosshairCentered()) {
    at = Vec3(0, 0, 0);
    } else {
    float pw = 1.f;
    vp.project(at.x, at.y, at.z, pw);
    if(pw <= 0.f)
      return;
    at /= pw;
    }

  const float scale = GameHost::inst().widgetInterfaceScale(&owner);
  const float x     = (0.5f * at.x + 0.5f) * float(w);
  const float y     = (0.5f * at.y + 0.5f) * float(h);
  const float r     = Crosshair::radius(spread, camera->fovY(), float(h), scale);
  Crosshair::paint(p, Crosshair::shape(x, y, r, scale), scale);
  }

int SystemHud::barHeight(const Widget& owner, int winW) const {
  if(barBack == nullptr)
    return 0;
  const float scale = GameHost::inst().widgetInterfaceScale(&owner);
  const float destW = 200.f * scale * float(std::min(winW, 800)) / 800.f;
  return int(float(barBack->h()) * destW / float(std::max(barBack->w(), 1)));
  }

void SystemHud::drawBarRect(Painter& p, const Texture2d* backTex, const Texture2d* fillTex,
                            int x, int y, int w, int h, float v, float scale,
                            const Color& tint, float mark) {
  if(fillTex == nullptr || w <= 0 || h <= 0)
    return;
  v = std::clamp(v, 0.f, 1.f);
  if(backTex != nullptr && !backTex->isEmpty()) {
    p.setBrush(*backTex);
    p.drawRect(x, y, w, h, 0, 0, backTex->w(), backTex->h());
    const float k       = float(w) / float(std::max(backTex->w(), 1));
    const float destHin = float(h) * 24.f / 32.f;
    const int   dy      = int(0.5f * (float(h) - destHin));
    const float pd      = 9.f * k;
    p.setBrush(Brush(*fillTex, tint, Painter::Alpha));
    p.drawRect(x + int(pd), y + dy, int(float(std::max(0.f, float(w) - pd * 2.f)) * v), int(destHin),
               0, 0, fillTex->w(), fillTex->h());
    if(mark > 0.f && mark < 1.f) {
      const int mx = x + int(pd) + int(float(std::max(0.f, float(w) - pd * 2.f)) * mark);
      p.setBrush(Brush(Color(.9f, .8f, .55f, .9f), Painter::Alpha));
      p.drawRect(mx, y + dy, std::max(1, int(scale)), int(destHin));
      }
    } else {
    p.setBrush(Brush(*fillTex, tint, Painter::Alpha));
    p.drawRect(x, y, int(float(w) * v), h, 0, 0, fillTex->w(), fillTex->h());
    if(mark > 0.f && mark < 1.f) {
      const int mx = x + int(float(w) * mark);
      p.setBrush(Brush(Color(.9f, .8f, .55f, .9f), Painter::Alpha));
      p.drawRect(mx, y, std::max(1, int(scale)), h);
      }
    }
  }

void SystemHud::drawBar(Painter& p, const Widget& owner, int winW, const Texture2d* bar,
                        int x, int y, float v, AlignFlag flg,
                        float height, const Color& tint, float mark) {
  if(barBack == nullptr || bar == nullptr)
    return;
  const float scale = GameHost::inst().widgetInterfaceScale(&owner);
  const float destW = 200.f * scale * float(std::min(winW, 800)) / 800.f;
  const float k     = float(destW) / float(std::max(barBack->w(), 1));
  const float destH = float(barBack->h()) * k * height;

  if(flg & AlignRight)
    x -= int(destW);
  else if(flg & AlignHCenter)
    x -= int(destW) / 2;
  if(flg & AlignBottom)
    y -= int(destH);

  drawBarRect(p, barBack, bar, x, y, int(destW), int(destH), v, scale, tint, mark);
  }

void SystemHud::drawMsg(Painter& p, const Widget& owner, int winW, DialogMenu& dialogs) {
  if(barBack == nullptr)
    return;
  const float scale = GameHost::inst().widgetInterfaceScale(&owner);
  const float destW = 200.f * scale * float(std::min(winW, 800)) / 800.f;
  const float k     = float(destW) / float(std::max(barBack->w(), 1));
  const float destH = float(barBack->h()) * k;
  const int   y     = 10 + int(destH) + 10;
  dialogs.drawMsg(p, y);
  }

void SystemHud::drawProgress(Painter& p, int x, int y, int w, int h, float v) {
  if(loadBox == nullptr || loadVal == nullptr)
    return;
  if(v < 0.1f)
    v = 0.1f;
  p.setBrush(*loadBox);
  p.drawRect(x, y, w, h, 0, 0, loadBox->w(), loadBox->h());

  int paddL = int((float(w) * 75.f) / float(loadBox->w()));
  int paddT = int((float(h) * 10.f) / float(loadBox->h()));

  p.setBrush(*loadVal);
  p.drawRect(x + paddL, y + paddT, int(float(w - 2 * paddL) * v), h - 2 * paddT,
             0, 0, loadVal->w(), loadVal->h());
  }

void SystemHud::drawLoading(Painter& p, int x, int y, int w, int h) {
  float v = float(GameHost::inst().loadingProgress()) / 100.f;
  drawProgress(p, x, y, w, h, v);
  }

void SystemHud::drawSaving(Painter& p, const Widget& owner, int w, int h) {
  if(auto* back = GameHost::inst().loadingBanner()) {
    p.setBrush(Brush(*back, Painter::NoBlend));
    p.drawRect(0, 0, w, h, 0, 0, back->w(), back->h());
    }

  if(saveback == nullptr)
    saveback = Resources::loadTexture("SAVING.TGA");
  if(saveback == nullptr)
    return;

  const float scale = GameHost::inst().widgetInterfaceScale(&owner);
  int szX = Settings::options().saveGameImageSize.w;
  int szY = Settings::options().saveGameImageSize.h;
  if(szX <= 460 || szY <= 300) {
    szX = 460;
    szY = 300;
    }
  szX = int(float(szX) * scale);
  szY = int(float(szY) * scale);
  drawSavingBox(p, *saveback, w, h, szX, szY, scale);
  }

void SystemHud::drawSavingBox(Painter& p, const Texture2d& back,
                              int winW, int winH, int sw, int sh, float scale) {
  const int x = (winW - sw) / 2;
  const int y = (winH - sh) / 2;
  p.setBrush(back);
  for(int i = 0; i < 10; ++i)
    p.drawRect(x, y, sw, sh, 0, 0, back.w(), back.h());

  float v = float(GameHost::inst().loadingProgress()) / 100.f;
  drawProgress(p, x + int(100.f * scale), y + sh - int(75.f * scale),
               sw - 2 * int(100.f * scale), int(40.f * scale), v);
  }
