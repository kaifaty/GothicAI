#pragma once

#include <Tempest/Timer>
#include <Tempest/Widget>

#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

#include "ui/frontmenu.h"
#include "ui/systemscreens.h"
#include "utils/keycodec.h"

class MenuRoot;
class Npc;

class GameMenu : public Tempest::Widget {
  public:
    GameMenu(MenuRoot& owner, KeyCodec& keyCodec, std::string_view menuSection, KeyCodec::Action keyClose);
    ~GameMenu() override;

    void reloadItems();
    void setPlayer(const Npc& pl);

    void onKeyboard(KeyCodec::Action k);
    void onMouseDown(Tempest::MouseEvent& e);
    bool onMouseDrag(const Tempest::Point& pos);
    void onMouseUp();
    void onTick();
    void processMusicTheme();

    KeyCodec::Action keyClose() const { return kClose; }

    // the bench's `diary` command: the next diary opens on «Летопись» as set here, then it is reset
    struct BenchDiary {
      bool    chronicle = false;
      int32_t feat      = -1;
      bool    open      = false;
      };
    static BenchDiary benchDiary;

  protected:
    void mouseMoveEvent(Tempest::MouseEvent& event) override;
    void paintEvent (Tempest::PaintEvent& event) override;
    void resizeEvent(Tempest::SizeEvent&  event) override;

  private:
    struct ChronicleDialog;
    struct ChronicleRow;

    MenuRoot&              owner;
    KeyCodec&              keyCodec;
    Tempest::Timer         timer;
    KeyCodec::Action       kClose = KeyCodec::Escape;
    SystemScreens::State   state;
    FrontMenu              front;            // the look out of a game
    FrontMenu::Hit         dragged;          // the bar whose knob the mouse holds

    void                      place();
    void                      select(size_t item);

    void                      addChronicleItems();
    static bool               isChronicle(const SystemScreens::Item& it);
    static bool               isChronicleSlot(const SystemScreens::Item& it);
    std::vector<ChronicleRow> chronicleRows() const;
    int32_t                   chronicleFeatCount() const;
    const Tempest::Texture2d* chronicleImage(const std::string& path);
    void                      drawChronicle(Tempest::Painter& p, SystemScreens::Item& it, int x, int y, int w, int h);
    void                      execChronicle(SystemScreens::Item& list);
    void                      applyBenchDiary();
    void                      drawChronicleFrame(Tempest::Painter& p);
  };
