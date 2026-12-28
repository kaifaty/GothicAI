#pragma once

#include <Tempest/Color>
#include <Tempest/Matrix4x4>
#include <Tempest/Painter>
#include <Tempest/Rect>
#include <Tempest/Texture2d>
#include <Tempest/Widget>

#include <cstdint>

#include "world/focus.h"

class DialogMenu;
class PlayerControl;
class Npc;

// Declarative system HUD renderer ("gothic:hud" + UiThemeDef via ModUiRenderer)
// extracted from MainWindow::paintEvent. Kept strictly separate from ModHudOverlay::widgets.
class SystemHud final {
  public:
    SystemHud();

    void clearBackground();
    void paintPortal(Tempest::Painter& p, const Tempest::Rect& rect, bool inTransit);

    void paint(Tempest::Painter& p, const Tempest::Widget& owner, int w, int h,
               const PlayerControl& player, DialogMenu& dialogs,
               bool inventoryActive, double fpsValue);

    void drawBar(Tempest::Painter& p, const Tempest::Widget& owner, int winW,
                 const Tempest::Texture2d* bar, int x, int y, float v, Tempest::AlignFlag flg,
                 float height = 1.f, const Tempest::Color& tint = Tempest::Color(1, 1, 1, 1),
                 float mark = -1.f);

  private:
    void paintFocus(Tempest::Painter& p, const Tempest::Widget& owner, int w, int h,
                    const PlayerControl& player, const DialogMenu& dialogs,
                    const Focus& fc, const Tempest::Matrix4x4& vp);
    void paintFocusBox(Tempest::Painter& p, Tempest::Rect rect);
    void paintCrosshair(Tempest::Painter& p, const Tempest::Widget& owner, int w, int h,
                        const PlayerControl& player, const DialogMenu& dialogs,
                        const Tempest::Matrix4x4& vp);
    void drawMsg(Tempest::Painter& p, const Tempest::Widget& owner, int w, DialogMenu& dialogs);
    void drawProgress(Tempest::Painter& p, int x, int y, int w, int h, float v);
    void drawLoading(Tempest::Painter& p, int x, int y, int w, int h);
    void drawSaving(Tempest::Painter& p, const Tempest::Widget& owner, int w, int h);
    void drawSavingBox(Tempest::Painter& p, const Tempest::Texture2d& back,
                       int winW, int winH, int sw, int sh, float scale);
    void drawBarRect(Tempest::Painter& p, const Tempest::Texture2d* backTex,
                     const Tempest::Texture2d* fillTex, int x, int y, int w, int h,
                     float v, float scale, const Tempest::Color& tint, float mark);
    int  barHeight(const Tempest::Widget& owner, int winW) const;

    Tempest::Texture2d        background;
    Tempest::Texture2d        transitLight;
    uint64_t                  lastTransitFrame = 0;
    const Tempest::Texture2d* loadBox  = nullptr;
    const Tempest::Texture2d* loadVal  = nullptr;
    const Tempest::Texture2d* barBack  = nullptr;
    const Tempest::Texture2d* barHp    = nullptr;
    const Tempest::Texture2d* barMisc  = nullptr;
    const Tempest::Texture2d* barMana  = nullptr;
    const Tempest::Texture2d* focusImg = nullptr;
    const Tempest::Texture2d* saveback = nullptr;
  };
