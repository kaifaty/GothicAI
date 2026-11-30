#pragma once

#include "graphics/inventoryrenderer.h"
#include "modkit/modui.h"
#include "moduirenderer.h"

#include <Tempest/CommandBuffer>
#include <Tempest/Texture2d>
#include <Tempest/Widget>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

class KeyCodec;

// Native declarative UI panel opened by mods via `tx:show_panel(spec)` (Phase 4 + Mod-UI v1.1).
// Supports both v1.0 flat rows/actions and v1.1 composable UiNode trees with 3D item previews.
class ModPanelMenu : public Tempest::Widget {
  public:
    explicit ModPanelMenu(const KeyCodec& key);

    void show(const modkit::PanelSpec& spec);
    void close();
    void onWorldChanged();
    bool isActive() const { return active; }
    bool hasPreview() const { return hasItemPreview; }
    void tick(uint64_t dt);
    void draw(Tempest::Encoder<Tempest::CommandBuffer>& cmd);

    // Deterministic hooks for testbench visual/functional verification.
    bool        benchTriggerAction(std::string_view actionId);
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
    struct ActionEntry final {
      std::string id;
      bool        enabled = true;
      };

    void rebuildActionList(bool preserveSelection);
    int  hitButtonAt(int mx, int my) const;
    void moveAction(int delta);
    void scrollContent(int delta);
    void triggerActionById(std::string_view actionId, bool enabled);
    void triggerSelectedAction();

    const KeyCodec&                        keycodec;
    const Tempest::Texture2d*              backTex        = nullptr;
    const Tempest::Texture2d*              slotTex        = nullptr;
    InventoryRenderer                      previewRenderer;
    float                                  previewSpinDeg = 0.f;
    uint32_t                               previewDraws   = 0;
    bool                                   hasItemPreview = false;
    modkit::PanelSpec                      currentSpec;
    std::vector<ActionEntry>               actionList;
    std::vector<ModUiRenderer::ButtonHit>  paintedHits;
    size_t                                 selectedAction = 0;
    std::string                            hoveredButtonId;
    size_t                                 rowScroll      = 0;
    int                                    bodyScrollPx   = 0;
    int                                    maxBodyScroll  = 0;
    bool                                   active         = false;
  };
