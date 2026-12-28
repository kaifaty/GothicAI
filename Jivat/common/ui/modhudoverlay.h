#pragma once

#include "modkit/modui.h"

#include <Tempest/Texture2d>
#include <Tempest/Widget>

#include <functional>
#include <map>
#include <string>
#include <string_view>

// Non-interactive persistent HUD overlay for mods (`tx:set_hud` / `tx:remove_hud`).
// Anchors mod HUD cards into screen safe zones without intercepting gameplay input.
class ModHudOverlay : public Tempest::Widget {
  public:
    ModHudOverlay();

    void setSuppressedCheck(std::function<bool()> fn) { suppressedFn = std::move(fn); }
    void setThemeId(std::string id) { themeIdOverride = std::move(id); }
    void setWidget(const modkit::HudWidgetSpec& spec);
    void removeWidget(std::string_view id);
    void clearForMod(std::string_view modId);
    void onWorldChanged();

    size_t      widgetCount() const noexcept { return widgets.size(); }
    std::string statusSummary() const;

  protected:
    void paintEvent(Tempest::PaintEvent& e) override;

  private:
    const Tempest::Texture2d*                    backTex = nullptr;
    std::string                                  themeIdOverride;
    std::function<bool()>                        suppressedFn;
    std::map<std::string, modkit::HudWidgetSpec> widgets;
  };
