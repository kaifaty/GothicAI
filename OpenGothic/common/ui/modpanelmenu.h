#pragma once

#include "modkit/modcombat.h"

#include <Tempest/Texture2d>
#include <Tempest/Widget>

#include <cstdint>
#include <string>

class KeyCodec;

// Native declarative UI panel opened by mods via `tx:show_panel(spec)` (Phase 4).
// Renders typed rows and selectable action buttons using Gothic's own stone backdrop and fonts.
class ModPanelMenu : public Tempest::Widget {
  public:
    explicit ModPanelMenu(const KeyCodec& key);

    void show(const modkit::PanelSpec& spec);
    void close();
    bool isActive() const { return active; }
    void tick(uint64_t dt);

    void keyDownEvent   (Tempest::KeyEvent&   e) override;
    void keyRepeatEvent (Tempest::KeyEvent&   e) override;
    void keyUpEvent     (Tempest::KeyEvent&   e) override;
    void mouseDownEvent (Tempest::MouseEvent& e) override;
    void mouseMoveEvent (Tempest::MouseEvent& e) override;
    void mouseWheelEvent(Tempest::MouseEvent& e) override;

  protected:
    void paintEvent(Tempest::PaintEvent& e) override;

  private:
    int  actionAtPoint(int mx, int my) const;
    void moveAction(int delta);
    void scrollRows(int delta);
    void triggerSelectedAction();

    const KeyCodec&           keycodec;
    const Tempest::Texture2d* backTex        = nullptr;
    modkit::PanelSpec         currentSpec;
    size_t                    selectedAction = 0;
    size_t                    rowScroll      = 0;
    bool                      active         = false;
  };
