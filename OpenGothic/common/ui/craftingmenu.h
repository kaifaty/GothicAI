#pragma once

#include <Tempest/CommandBuffer>
#include <Tempest/Texture2d>
#include <Tempest/Widget>

#include <cstdint>
#include <string>
#include <vector>

#include "graphics/inventoryrenderer.h"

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
    void onWorldChanged();
    bool isActive() const { return active; }
    void tick(uint64_t dt);
    void draw(Tempest::Encoder<Tempest::CommandBuffer>& cmd);

    // Deterministic hooks for testbench visual/functional verification.
    bool        benchCraftSelected();
    uint32_t    previewDrawCount() const { return previewDraws; }
    std::string statusSummary() const;

    void keyDownEvent   (Tempest::KeyEvent&   e) override;
    void keyRepeatEvent (Tempest::KeyEvent&   e) override;
    void keyUpEvent     (Tempest::KeyEvent&   e) override;
    void mouseDownEvent (Tempest::MouseEvent& e) override;
    void mouseMoveEvent (Tempest::MouseEvent& e) override;
    void mouseWheelEvent(Tempest::MouseEvent& e) override;

  protected:
    void paintEvent(Tempest::PaintEvent& e) override;

  private:
    struct Layout {
      float scale       = 1.f;
      int   panelW      = 0;
      int   panelH      = 0;
      int   px          = 0;
      int   py          = 0;
      int   pad         = 0;
      int   lineH       = 0;
      int   ruleH       = 1;
      int   headerY     = 0;
      int   headerRuleY = 0;
      int   contentTop  = 0;
      int   contentH    = 0;
      int   leftX       = 0;
      int   leftW       = 0;
      int   rightX      = 0;
      int   rightW      = 0;
      int   footerRuleY = 0;
      int   actY        = 0;
      int   actH        = 0;
      int   craftBtnX   = 0;
      int   craftBtnW   = 0;
      int   closeBtnX   = 0;
      int   closeBtnW   = 0;
      size_t maxVisible = 1;
      };

    Layout      computeLayout() const;
    int         recipeAtPoint(int mx, int my) const;
    int         actionAtPoint(int mx, int my) const;
    void        refreshRecipes();
    void        moveSelection(int delta);
    void        craftSelected();
    std::string displayNameForItem(std::string_view canonicalId) const;

    const KeyCodec&                      keycodec;
    const Tempest::Texture2d*            backTex  = nullptr;
    const Tempest::Texture2d*            slotTex  = nullptr;
    InventoryRenderer                    previewRenderer;
    float                                previewSpinDeg = 0.f;
    uint32_t                             previewDraws   = 0;
    Npc*                                 player   = nullptr;
    Interactive*                         station  = nullptr;
    std::string                          stationTitle;
    std::string                          stationScheme;
    std::vector<const modkit::RecipeDef*> recipes;
    size_t                               selected = 0;
    size_t                               scroll   = 0;
    int                                  hoveredRecipe = -1;
    int                                  hoveredAction = -1;
    std::string                          statusText;
    bool                                 statusError = false;
    uint64_t                             statusTimerMs = 0;
    bool                                 active   = false;
  };
