#pragma once

#include "modkit/modui.h"
#include "modkit/modui_screens.h"

#include <Tempest/Color>
#include <Tempest/Painter>
#include <Tempest/Rect>
#include <Tempest/Texture2d>

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

class GthFont;
class InventoryRenderer;
namespace modkit { class ContentRegistry; }

// Shared two-pass declarative layout & painter for Mod-UI v1.2+ and Phase M3 system UI.
class ModUiRenderer final {
  public:
    enum class DrawPass : uint8_t {
      All   = 0,
      Back  = 1,
      Front = 2,
      };

    struct ControlHit final {
      modkit::UiNodeKind kind      = modkit::UiNodeKind::Button;
      std::string        id;
      std::string        subId;    // option/item/slot id for Tabs / List / ItemGrid / ChoiceBox / SaveSlotList / DialogChoices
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

    struct SaveSlotItem final {
      int32_t                   slotId     = 0;
      std::string               id;
      std::string               title;
      std::string               subtitle;
      bool                      empty      = false;
      bool                      compatible = true;
      bool                      selected   = false;
      bool                      hasWarning = false;
      const Tempest::Texture2d* thumb      = nullptr;
      };

    struct DialogChoiceItem final {
      size_t            index    = 0;
      std::string       id;
      std::string       text;
      bool              enabled  = true;
      bool              selected = false;
      modkit::PanelTone tone     = modkit::PanelTone::Normal;
      };

    struct DocumentPageData final {
      std::string title;
      std::string text;
      std::string backTex;
      std::string font;
      int32_t     marginLeft   = 0;
      int32_t     marginTop    = 0;
      int32_t     marginRight  = 0;
      int32_t     marginBottom = 0;
      bool        showMarker   = false;
      float       markerNormX  = 0.f;
      float       markerNormY  = 0.f;
      };

    struct ItemGridSlotData final {
      int32_t                   slotIndex = 0;
      std::string               itemId;
      std::string               label;
      uint32_t                  count     = 0;
      bool                      equipped  = false;
      bool                      selected  = false;
      bool                      enabled   = true;
      const Tempest::Texture2d* iconTex   = nullptr;
      };

    struct ItemGridInfo final {
      int32_t                       columns      = 5;
      int32_t                       rows         = 0;
      int32_t                       totalSlots   = 0;
      int32_t                       scrollRow    = 0;
      int32_t                       selectedSlot = -1;
      bool                          active       = true;
      std::vector<ItemGridSlotData> slots;
      };

    struct UiDataResolver final {
      std::function<bool(std::string_view key, std::string& out)>                         getString;
      std::function<bool(std::string_view key, float& out)>                               getFloat;
      std::function<bool(std::string_view key, int32_t& out)>                             getInt;
      std::function<bool(std::string_view key, bool& out)>                                getBool;
      std::function<bool(std::string_view expr, bool& out)>                               evalCondition;
      std::function<const Tempest::Texture2d*(std::string_view key)>                      getTexture;
      std::function<bool(std::string_view key, std::vector<modkit::UiOptionItem>& out)>   getOptions;
      std::function<bool(std::string_view key, std::vector<SaveSlotItem>& out)>           getSaveSlots;
      std::function<bool(std::string_view key, std::vector<DialogChoiceItem>& out)>       getDialogChoices;
      std::function<bool(std::string_view key, DocumentPageData& out)>                    getDocumentPage;
      std::function<bool(std::string_view sourceOrBind, ItemGridInfo& out)>               getItemGrid;
      };

    struct PaintContext;

    struct SystemPaintHooks final {
      std::function<bool(Tempest::Painter& painter, DrawPass pass,
                         const modkit::UiNode& node, int slotIndex,
                         int x, int y, int w, int h)> paintItemGridSlot;
      std::function<bool(PaintContext& ctx, const modkit::UiNode& node,
                         int x, int y, int w, int h)> paintCustomNode;
      };

    struct PaintContext final {
      Tempest::Painter&                 painter;
      float                             scale            = 1.f;
      const Tempest::Texture2d*         slotTex          = nullptr;
      InventoryRenderer*                previewRenderer  = nullptr;
      float                             previewSpinDeg   = 0.f;
      uint32_t*                         previewDraws     = nullptr;
      std::vector<ControlHit>*          controlHits      = nullptr;
      std::vector<ListBounds>*          listBounds       = nullptr;
      const std::map<std::string, int>* listScrolls      = nullptr;
      std::string_view                  selectedControlId;
      std::string_view                  hoveredControlId;
      std::string_view                  hoveredSubId;
      std::string_view                  editingInputId;
      std::string_view                  editingInputText;
      bool                              caretVisible     = false;
      bool                              compact          = false;

      // Phase M3 system UI & theming extensions (trailing defaults preserve aggregate init).
      const modkit::UiThemeDef*         theme            = nullptr;
      const modkit::ContentRegistry*    registry         = nullptr;
      std::string_view                  locale           = "default";
      const UiDataResolver*             resolver         = nullptr;
      const SystemPaintHooks*           hooks            = nullptr;
      DrawPass                          drawPass         = DrawPass::All;
      std::string_view                  selectedSubId;
      int8_t                            inGameOverride   = -1;
      };

    static int  measureList(const std::vector<modkit::UiNode>& nodes, int availW,
                            float scale, bool compact, int defaultGap = -1);
    static int  measureNode(const modkit::UiNode& node, int availW,
                            float scale, bool compact);
    static int  measureList(const std::vector<modkit::UiNode>& nodes, int availW,
                            float scale, bool compact, int defaultGap,
                            const modkit::UiThemeDef* theme,
                            const modkit::ContentRegistry* registry,
                            std::string_view locale);
    static int  measureNode(const modkit::UiNode& node, int availW,
                            float scale, bool compact,
                            const modkit::UiThemeDef* theme,
                            const modkit::ContentRegistry* registry,
                            std::string_view locale);

    static void paintList(PaintContext& ctx, const std::vector<modkit::UiNode>& nodes,
                          int x, int y, int w, int clipTop, int clipBottom, int defaultGap = -1);
    static void paintNode(PaintContext& ctx, const modkit::UiNode& node,
                          int x, int y, int w, int h, int clipTop, int clipBottom);
    static void paintScreen(PaintContext& ctx, const modkit::UiScreenDef& screen,
                            int x, int y, int w, int h);

    static Tempest::Rect resolveRect(const modkit::UiRectSpec& rect,
                                     int parentX, int parentY, int parentW, int parentH, float scale);
    static Tempest::Rect resolveNodeRect(const modkit::UiNode& node,
                                         int parentX, int parentY, int parentW, int parentH, float scale);

    static std::string      resolveLocalizedText(std::string_view raw,
                                                 const modkit::ContentRegistry* registry,
                                                 std::string_view locale);
    static std::string      resolveNodeText(const PaintContext& ctx, const modkit::UiNode& node,
                                            std::string_view fallbackRaw);
    static bool             evaluateVisibleWhen(const PaintContext& ctx, const modkit::UiNode& node);
    static void             parseChoiceBox(std::string_view raw, std::string& outLabel,
                                           std::vector<modkit::UiOptionItem>& outOptions);
    static std::string_view defaultLocale() noexcept;
    static const modkit::UiThemeDef* resolveTheme(const modkit::ContentRegistry* registry,
                                                  std::string_view ownerMod,
                                                  std::string_view role,
                                                  std::string_view overrideId = {}) noexcept;

    static bool containsItemPreview(const std::vector<modkit::UiNode>& nodes) noexcept;
    static void collectControls(const std::vector<modkit::UiNode>& nodes,
                                std::vector<std::pair<std::string, bool>>& out);
    static void collectControls(const std::vector<modkit::UiNode>& nodes,
                                std::vector<std::pair<std::string, bool>>& out,
                                const PaintContext* visibilityCtx);
    static const modkit::UiNode* findNodeById(const std::vector<modkit::UiNode>& nodes,
                                              std::string_view id) noexcept;

  private:
    static int  measureSystemNode(const modkit::UiNode& node, int availW, float scale, bool compact,
                                  const modkit::UiThemeDef* theme,
                                  const modkit::ContentRegistry* registry,
                                  std::string_view locale);
    static void paintSystemNode(PaintContext& ctx, const modkit::UiNode& node,
                                int x, int y, int w, int h, int clipTop, int clipBottom);
    static void paintTabsAndListNode(PaintContext& ctx, const modkit::UiNode& node,
                                     int x, int y, int w, int h, int clipTop, int clipBottom);

    static const GthFont& resolveFont(const modkit::UiThemeDef* theme, std::string_view nodeFont,
                                      int fontType, float scale);
    static Tempest::Color resolveAccentColor(const modkit::UiThemeDef* theme, modkit::PanelTone tone, float alpha);
    static Tempest::Color resolveDangerColor(const modkit::UiThemeDef* theme, float alpha);
    static Tempest::Color resolveTextColor(const modkit::UiThemeDef* theme, float alpha);
  };
