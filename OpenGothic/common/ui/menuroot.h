#pragma once

#include <Tempest/Widget>

#include <memory>
#include <string_view>
#include <vector>

#include "utils/keycodec.h"

class GameMenu;
class Npc;

class MenuRoot : public Tempest::Widget {
  public:
    explicit MenuRoot(KeyCodec& keyCodec);
    ~MenuRoot() override;

    void setMainMenu();
    void setMenu(std::string_view menu, KeyCodec::Action key = KeyCodec::Escape);
    void setMenu(GameMenu* w);
    void pushMenu(GameMenu* w);
    void popMenu();
    void closeAll();
    bool isActive() const;
    void setPlayer(const Npc& pl);
    void processMusicTheme();

    void showVersion(bool s);
    bool hasVersionLine() const;
    void redraw();

    void mouseWheelEvent(Tempest::MouseEvent& event) override;
    void keyRepeatEvent (Tempest::KeyEvent&   event) override;
    void keyDownEvent   (Tempest::KeyEvent&   event) override;

  protected:
    void resizeEvent    (Tempest::SizeEvent&  event) override;
    void mouseDownEvent (Tempest::MouseEvent& event) override;
    void mouseUpEvent   (Tempest::MouseEvent& event) override;
    void mouseDragEvent (Tempest::MouseEvent& event) override;

  private:
    friend class GameMenu;

    void initSettings();
    bool hasMenu(std::string_view name) const;

    int32_t                                menuLanguage = -1;
    GameMenu*                              current      = nullptr;
    std::vector<std::unique_ptr<GameMenu>> menuStack;
    KeyCodec&                              keyCodec;

    Tempest::Event::KeyType                cheatCode[6] = {};
    bool                                   showVersionHint = false;
  };
