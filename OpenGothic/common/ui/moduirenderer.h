#pragma once

#include "modkit/modui.h"

#include <Tempest/Painter>
#include <Tempest/Texture2d>

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

class InventoryRenderer;

// Shared two-pass declarative layout & painter for Mod-UI v1.2 (`ModPanelMenu` and `ModHudOverlay`).
class ModUiRenderer final {
  public:
    struct ControlHit final {
      modkit::UiNodeKind kind      = modkit::UiNodeKind::Button;
      std::string        id;
      std::string        subId;    // option/item id for Tabs / List
      bool               enabled   = true;
      int                x         = 0;
      int                y         = 0;
      int                w         = 0;
      int                h         = 0;
      int                trackX    = 0;
      int                trackW    = 0;
      float              minVal    = 0.f;
      float              maxVal    = 100.f;
      float              step      = 1.f;
      float              numVal    = 0.f;
      bool               checked   = false;
      std::string        textVal;
      int32_t            maxLength = modkit::UiLimits::DefaultInputLength;
      };

    struct ListBounds final {
      std::string id;
      int         x         = 0;
      int         y         = 0;
      int         w         = 0;
      int         h         = 0;
      int         maxScroll = 0;
      };

    struct PaintContext final {
      Tempest::Painter&               painter;
      float                           scale            = 1.f;
      const Tempest::Texture2d*       slotTex          = nullptr;
      InventoryRenderer*              previewRenderer  = nullptr;
      float                           previewSpinDeg   = 0.f;
      uint32_t*                       previewDraws     = nullptr;
      std::vector<ControlHit>*        controlHits      = nullptr;
      std::vector<ListBounds>*        listBounds       = nullptr;
      const std::map<std::string, int>* listScrolls    = nullptr;
      std::string_view                selectedControlId;
      std::string_view                hoveredControlId;
      std::string_view                hoveredSubId;
      std::string_view                editingInputId;
      std::string_view                editingInputText;
      bool                            caretVisible     = false;
      bool                            compact          = false;
      };

    static int  measureList(const std::vector<modkit::UiNode>& nodes, int availW,
                            float scale, bool compact, int defaultGap = -1);
    static int  measureNode(const modkit::UiNode& node, int availW,
                            float scale, bool compact);

    static void paintList(PaintContext& ctx, const std::vector<modkit::UiNode>& nodes,
                          int x, int y, int w, int clipTop, int clipBottom, int defaultGap = -1);
    static void paintNode(PaintContext& ctx, const modkit::UiNode& node,
                          int x, int y, int w, int h, int clipTop, int clipBottom);

    static bool containsItemPreview(const std::vector<modkit::UiNode>& nodes) noexcept;
    static void collectControls(const std::vector<modkit::UiNode>& nodes,
                                std::vector<std::pair<std::string, bool>>& out);
    static const modkit::UiNode* findNodeById(const std::vector<modkit::UiNode>& nodes,
                                              std::string_view id) noexcept;
  };
