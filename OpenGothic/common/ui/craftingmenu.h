#pragma once

#include <Tempest/Texture2d>
#include <Tempest/Widget>

#include <cstdint>
#include <string>
#include <vector>

class Interactive;
class KeyCodec;
class Npc;

namespace modkit {
struct RecipeDef;
}

class CraftingMenu : public Tempest::Widget {
  public:
    explicit CraftingMenu(const KeyCodec& key);

    void open(Npc& player, Interactive& station);
    void close();
    bool isActive() const { return active; }
    void tick(uint64_t dt);

    void keyDownEvent   (Tempest::KeyEvent&   e) override;
    void keyRepeatEvent (Tempest::KeyEvent&   e) override;
    void keyUpEvent     (Tempest::KeyEvent&   e) override;
    void mouseWheelEvent(Tempest::MouseEvent& e) override;

  protected:
    void paintEvent(Tempest::PaintEvent& e) override;

  private:
    void refreshRecipes();
    void moveSelection(int delta);
    void craftSelected();
    std::string displayNameForItem(std::string_view canonicalId) const;

    const KeyCodec&                      keycodec;
    const Tempest::Texture2d*            backTex  = nullptr;
    const Tempest::Texture2d*            selTex   = nullptr;
    Npc*                                 player   = nullptr;
    Interactive*                         station  = nullptr;
    std::string                          stationTitle;
    std::string                          stationScheme;
    std::vector<const modkit::RecipeDef*> recipes;
    size_t                               selected = 0;
    size_t                               scroll   = 0;
    std::string                          statusText;
    bool                                 statusError = false;
    uint64_t                             statusTimerMs = 0;
    bool                                 active   = false;
  };
