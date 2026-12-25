#pragma once

#include <Tempest/Painter>
#include <Tempest/Point>
#include <Tempest/Rect>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "ui/frontdraw.h"
#include "ui/frontfont.h"
#include "ui/systemscreens.h"

// Two layouts of a menu screen out of a game, chosen by the screen itself (`layout_outgame`): "column", the title of
// the screen and its rows on the left over the living picture (ui/menubackdrop.h), and "window" for options, saves and
// questions. Only the look and the mouse: the rows, their values and what they do stay with SystemScreens. A screen
// that names no layout, and every screen in a game, is painted by SystemScreens in its own theme.
class FrontMenu final {
  public:
    // A place under the mouse: a row, an arrow of a choice (`step`), or a bar
    struct Hit {
      size_t        item  = 0;
      size_t        value = 0; // the item whose value the bar shows
      int           step  = 0;
      bool          bar   = false;
      Tempest::Rect rect;
      };

    // not in a game, the screen names a layout, there is a font, and the layout has a place for every row and text
    static bool supports(SystemScreens::State& st);
    // Everything the items show has a place. A window: one text over the rows (its title), rows with a value, the fields
    // of a save. A column: rows without values, its title is the title of the screen.
    static bool placesAll(const SystemScreens::State& st, std::string_view layout);

    void        paint(SystemScreens::State& st, Tempest::Painter& p, int w, int h);
    const Hit*  at(const Tempest::Point& pos) const;
    // moves the bar's knob to `x`
    static void slide(SystemScreens::State& st, const Hit& bar, int x);

  private:
    using Item  = SystemScreens::Item;
    using State = SystemScreens::State;

    struct Row {
      size_t      item  = 0;
      const Item* value = nullptr;
      };
    struct Page {
      const Item*      heading = nullptr; // the text over the rows
      std::vector<Row> rows, buttons;
      bool             saves = false, values = false;
      bool             whole = true; // nothing is left without a place
      };

    FrontDraw        draw;
    std::vector<Hit> hits;

    static Page read(const State& st, std::string_view layout);
    static int  windowWidth(const Page& page); // rem
    static std::string title(State& st, const Page& page);
    static std::string opener(const State& st);

    void column (State& st, const Page& page, Tempest::Painter& p, int h);
    void window (State& st, const Page& page, Tempest::Painter& p, int w, int h);
    void value  (State& st, const Row& row, Tempest::Painter& p, const Tempest::Rect& r, float size);
    void save   (State& st, const Row& row, Tempest::Painter& p, const Tempest::Rect& r, float size);
    void details(State& st, Tempest::Painter& p, const Tempest::Rect& r);
    void buttons(State& st, const Page& page, Tempest::Painter& p, int middle, int y);

    FrontFont::Style style(float size, float spacing=0) const { return {size*draw.scale(),size*spacing*draw.scale()}; }
    void text(Tempest::Painter& p, const FrontFont::Style& st, int x, int y, int h, std::string_view txt, const Tempest::Color& c) const {
      FrontFont::get()->draw(p,st,x,y,h,txt,c);
      }
  };
