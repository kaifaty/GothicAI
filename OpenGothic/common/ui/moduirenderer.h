#pragma once

#include "modkit/modui.h"

#include <Tempest/Painter>
#include <Tempest/Texture2d>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

class InventoryRenderer;

// Shared two-pass declarative layout & painter for Mod-UI v1.1 (`ModPanelMenu` and `ModHudOverlay`).
class ModUiRenderer final {
  public:
    struct ButtonHit final {
      std::string id;
      bool        enabled = true;
      int         x       = 0;
      int         y       = 0;
      int         w       = 0;
      int         h       = 0;
      };

    struct PaintContext final {
      Tempest::Painter&         painter;
      float                     scale            = 1.f;
      const Tempest::Texture2d* slotTex          = nullptr;
      InventoryRenderer*        previewRenderer  = nullptr;
      float                     previewSpinDeg   = 0.f;
      uint32_t*                 previewDraws     = nullptr;
      std::vector<ButtonHit>*   buttonHits       = nullptr;
      std::string_view          selectedButtonId;
      std::string_view          hoveredButtonId;
      bool                      compact          = false;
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
    static void collectButtons(const std::vector<modkit::UiNode>& nodes,
                               std::vector<std::pair<std::string, bool>>& out);
  };
