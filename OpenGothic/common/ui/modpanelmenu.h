#pragma once

#include "graphics/inventoryrenderer.h"
#include "modkit/itemprops.h"
#include "modkit/modui.h"
#include "moduirenderer.h"

#include <Tempest/CommandBuffer>
#include <Tempest/Texture2d>
#include <Tempest/Widget>

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

class KeyCodec;

// Native declarative UI panel opened by mods via `tx:show_panel(spec)` (Phase 4 + Mod-UI v1.1/v1.2).
// Supports v1.0 flat rows/actions, v1.1 composable UiNode trees with 3D item previews,
// and v1.2 interactive controls (tabs, list, toggle, slider, input).
class ModPanelMenu : public Tempest::Widget {
  public:
    explicit ModPanelMenu(const KeyCodec& key);

    void show(const modkit::PanelSpec& spec);
    void close();
    void setSystemActionHandler(std::function<bool(std::string_view panelId, std::string_view actionId)> fn) {
      systemActionHandler = std::move(fn);
      }
    void setThemeId(std::string id) { themeIdOverride = std::move(id); }
    void onWorldChanged();
    bool isActive() const { return active; }
    bool isEditingText() const { return !editingInputId.empty(); }
    const std::string& activePanelId() const { return currentSpec.id; }
    bool hasPreview() const { return hasItemPreview; }
    void tick(uint64_t dt);
    void draw(Tempest::Encoder<Tempest::CommandBuffer>& cmd);

    // Deterministic hooks for testbench visual/functional verification.
    bool        benchTriggerAction(std::string_view actionId);
    bool        benchSetControl(std::string_view controlId, std::string_view rawValue);
    uint32_t    previewDrawCount() const { return previewDraws; }
    std::string statusSummary() const;

    void textInputEvent (Tempest::TextInputEvent& e) override;
    void keyDownEvent   (Tempest::KeyEvent&   e) override;
    void keyRepeatEvent (Tempest::KeyEvent&   e) override;
    void keyUpEvent     (Tempest::KeyEvent&   e) override;
    void mouseDownEvent (Tempest::MouseEvent& e) override;
    void mouseUpEvent   (Tempest::MouseEvent& e) override;
    void mouseDragEvent (Tempest::MouseEvent& e) override;
    void mouseMoveEvent (Tempest::MouseEvent& e) override;
    void mouseWheelEvent(Tempest::MouseEvent& e) override;

  protected:
    void paintEvent(Tempest::PaintEvent& e) override;

  private:
    struct ControlEntry final {
      std::string id;
      bool        enabled = true;
      };

    void rebuildControlList(bool preserveSelection);
    int  hitControlAt(int mx, int my) const;
    void selectControlById(std::string_view id);
    void moveControl(int delta);
    void scrollContent(int delta, int mx = -1, int my = -1);
    void triggerActionById(std::string_view actionId, bool enabled);
    void emitControlChange(std::string_view controlId, modkit::UiNodeKind kind,
                           const modkit::ItemPropValue& value);
    void commitEditingInput(bool emitEvent);
    void updateSliderFromX(const ModUiRenderer::ControlHit& hit, int mx, bool playSound);
    void activateFocusedControl();
    bool stepFocusedHorizontal(int delta);

    const KeyCodec&                         keycodec;
    const Tempest::Texture2d*               backTex          = nullptr;
    const Tempest::Texture2d*               slotTex          = nullptr;
    InventoryRenderer                       previewRenderer;
    float                                   previewSpinDeg   = 0.f;
    uint32_t                                previewDraws     = 0;
    bool                                    hasItemPreview   = false;
    modkit::PanelSpec                       currentSpec;
    std::vector<ControlEntry>               controlList;
    std::vector<ModUiRenderer::ControlHit>  paintedHits;
    std::vector<ModUiRenderer::ListBounds>  paintedLists;
    std::map<std::string, int>              listScrolls;
    size_t                                  selectedControl  = 0;
    std::string                             hoveredControlId;
    std::string                             hoveredSubId;
    std::string                             editingInputId;
    std::string                             draftInputText;
    int32_t                                 draftMaxLength   = modkit::UiLimits::DefaultInputLength;
    std::string                             draggingSliderId;
    float                                   lastSliderSent   = 0.f;
    uint64_t                                caretClockMs     = 0;
    size_t                                  rowScroll        = 0;
    int                                     bodyScrollPx     = 0;
    int                                     maxBodyScroll    = 0;
    bool                                    active           = false;
    std::string                             themeIdOverride;
    std::function<bool(std::string_view, std::string_view)> systemActionHandler;
  };
