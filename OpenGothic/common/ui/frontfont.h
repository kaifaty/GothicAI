#pragma once

#include <Tempest/Color>
#include <Tempest/Font>
#include <Tempest/Painter>

#include <string>
#include <string_view>
#include <vector>

// The letters of the menu out of a game (ui/frontmenu.h). Sizes, line heights and letter spacing are counted as on
// a web page, so the numbers of the reference page fit as they are.
//
// The font is Kurale, compiled in from assets/engine-core/fonts/Kurale-Regular.ttf. Without it the menu takes the
// page's own substitutes from Windows. OPENGOTHIC_MENU_FONT=<file> tries another one.
class FrontFont final {
  public:
    struct Style {
      float size    = 18;  // pixels
      float spacing = 0;   // after every letter, pixels
      };

    // null: no font, the menu keeps its original look
    static const FrontFont* get();

    int  width(const Style& st, std::string_view text) const;
    // `y` and `h`: the box of the line, the letters stand in its middle
    void draw(Tempest::Painter& p, const Style& st, int x, int y, int h, std::string_view text, const Tempest::Color& c) const;
    std::string elide(const Style& st, std::string_view text, int maxWidth) const;

  private:
    explicit FrontFont(const std::vector<uint8_t>& ttf);

    Tempest::Font face;
    float         ascent = 0, descent = 0; // of an em

    float         advance(const Style& st, uint32_t ch) const;
  };
