#pragma once

#include <Tempest/Color>
#include <Tempest/Painter>
#include <Tempest/Rect>
#include <Tempest/Texture2d>

#include <functional>

// Lines and ornament of the menu out of a game (ui/frontmenu.h). Numbers are pixels of a screen 1080 high.
class FrontDraw final {
  public:
    static const Tempest::Color Dark, Panel, Slot, Line, LineLow, LineHigh, Text, TextDim, Gold, Danger;

    // remakes the ornament when the size changes
    void  setScale(float s);
    int   px(float v) const;
    float scale() const { return scl; }

    void  fill   (Tempest::Painter& p, int x, int y, int w, int h, const Tempest::Color& c) const;
    // darkness on the left that goes away to the middle of the screen
    void  shade  (Tempest::Painter& p, int w, int h) const;
    // a line that fades away to its end
    void  fade   (Tempest::Painter& p, int x, int y, int w, bool toRight) const;
    // a soft gold band under the chosen row
    void  band   (Tempest::Painter& p, const Tempest::Rect& r) const;
    void  leaf   (Tempest::Painter& p, int x, int y) const;
    // a square on its corner, by the middle and the side
    void  diamond(Tempest::Painter& p, int x, int y) const;
    void  window (Tempest::Painter& p, const Tempest::Rect& r) const;
    void  divider(Tempest::Painter& p, const Tempest::Rect& window, int y) const;
    void  button (Tempest::Painter& p, const Tempest::Rect& r, bool chosen) const;
    void  frame  (Tempest::Painter& p, const Tempest::Rect& r, const Tempest::Color& c) const;

    static constexpr float Leaf = 14, ButtonHeight = 34;

  private:
    float              scl = 0;
    Tempest::Texture2d shadeTex, fadeTex, bandTex, leafTex, diamondTex, cornerTex, finialTex, endTex[2];

    using Shape = std::function<Tempest::Color(float x, float y)>;
    static Tempest::Texture2d draw(int w, int h, float sx, float sy, const Shape& shape);
    static void put(Tempest::Painter& p, const Tempest::Texture2d& t, const Tempest::Rect& r, bool flipX=false, bool flipY=false);
  };
