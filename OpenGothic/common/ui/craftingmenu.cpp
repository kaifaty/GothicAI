#include "craftingmenu.h"

#include <Tempest/Painter>

#include <algorithm>
#include <cmath>
#include <sstream>

#include "gothic.h"
#include "modkit/contentregistry.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"
#include "resources.h"
#include "utils/gthfont.h"
#include "utils/keycodec.h"
#include "world/objects/interactive.h"
#include "world/objects/npc.h"
#include "world/world.h"

using namespace Tempest;

CraftingMenu::CraftingMenu(const KeyCodec& key)
  : keycodec(key) {
  setFocusPolicy(NoFocus);
  backTex = Resources::loadTexture("INV_BACK.TGA");
  selTex  = Resources::loadTexture("INV_SLOT_HIGHLIGHTED.TGA");
  }

void CraftingMenu::open(Npc& pl, Interactive& st) {
  player        = &pl;
  station       = &st;
  stationScheme = std::string(st.schemeName());
  stationTitle  = std::string(st.displayName());
  if(stationTitle.empty())
    stationTitle = stationScheme.empty() ? "Crafting" : stationScheme;
  selected      = 0;
  scroll        = 0;
  statusText.clear();
  statusError   = false;
  statusTimerMs = 0;
  refreshRecipes();
  active = !recipes.empty();
  if(!active) {
    player  = nullptr;
    station = nullptr;
    return;
    }
  update();
  }

void CraftingMenu::close() {
  if(!active)
    return;
  active  = false;
  recipes.clear();
  statusText.clear();
  if(player!=nullptr)
    player->setInteraction(nullptr);
  player  = nullptr;
  station = nullptr;
  update();
  }

void CraftingMenu::tick(uint64_t dt) {
  if(!active)
    return;
  if(Gothic::inst().world()==nullptr || player==nullptr || station==nullptr) {
    close();
    return;
    }
  if(statusTimerMs>0) {
    if(dt>=statusTimerMs) {
      statusTimerMs = 0;
      statusText.clear();
      update();
      } else {
      statusTimerMs -= dt;
      }
    }
  }

void CraftingMenu::refreshRecipes() {
  recipes.clear();
  auto* world = Gothic::inst().world();
  if(world==nullptr)
    return;
  recipes = world->contentRegistry().recipesForStation(stationScheme);
  if(selected>=recipes.size())
    selected = recipes.empty() ? 0 : recipes.size()-1;
  }

void CraftingMenu::moveSelection(int delta) {
  if(recipes.empty())
    return;
  if(delta<0) {
    selected = (selected==0) ? recipes.size()-1 : selected-1;
    } else if(delta>0) {
    selected = (selected+1) % recipes.size();
    }
  update();
  }

void CraftingMenu::craftSelected() {
  if(!active || player==nullptr || station==nullptr || selected>=recipes.size())
    return;
  auto* world = Gothic::inst().world();
  if(world==nullptr)
    return;
  auto* mh = world->modHost();
  if(mh==nullptr) {
    statusText    = "Mod runtime unavailable";
    statusError   = true;
    statusTimerMs = 3000;
    update();
    return;
    }

  const auto* rec = recipes[selected];
  modkit::RealWorldAdapter adapter(*world);
  const auto res = mh->craftRecipe(adapter, player->entityId(), station->entityId(), rec->id);
  if(res.ok) {
    statusText    = "Crafted: " + (rec->title.empty() ? rec->id : rec->title);
    statusError   = false;
    statusTimerMs = 3000;
    } else {
    statusText    = res.error.empty() ? "Cannot craft" : res.error;
    statusError   = true;
    statusTimerMs = 3000;
    }
  update();
  }

void CraftingMenu::keyDownEvent(KeyEvent& e) {
  if(!active) {
    e.ignore();
    return;
    }
  const auto act = keycodec.tr(e);
  if(e.key==Event::K_ESCAPE || act==KeyCodec::Escape || act==KeyCodec::Inventory) {
    close();
    e.accept();
    return;
    }
  if(e.key==Event::K_Up || act==KeyCodec::Forward) {
    moveSelection(-1);
    e.accept();
    return;
    }
  if(e.key==Event::K_Down || act==KeyCodec::Back) {
    moveSelection(1);
    e.accept();
    return;
    }
  if(e.key==Event::K_Return || act==KeyCodec::ActionGeneric) {
    craftSelected();
    e.accept();
    return;
    }
  e.accept();
  }

void CraftingMenu::keyRepeatEvent(KeyEvent& e) {
  if(!active) {
    e.ignore();
    return;
    }
  const auto act = keycodec.tr(e);
  if(e.key==Event::K_Up || act==KeyCodec::Forward)
    moveSelection(-1);
  else if(e.key==Event::K_Down || act==KeyCodec::Back)
    moveSelection(1);
  e.accept();
  }

void CraftingMenu::keyUpEvent(KeyEvent& e) {
  if(active)
    e.accept();
  }

void CraftingMenu::mouseWheelEvent(MouseEvent& e) {
  if(!active) {
    e.ignore();
    return;
    }
  if(e.delta>0)
    moveSelection(-1);
  else if(e.delta<0)
    moveSelection(1);
  e.accept();
  }

std::string CraftingMenu::displayNameForItem(std::string_view canonicalId) const {
  if(auto* world = Gothic::inst().world()) {
    if(const auto* arch = world->contentRegistry().findItem(canonicalId)) {
      if(!arch->record.name.empty())
        return arch->record.name;
      }
    }
  return std::string(canonicalId);
  }

void CraftingMenu::paintEvent(PaintEvent& e) {
  if(!active || player==nullptr || station==nullptr)
    return;
  auto* world = Gothic::inst().world();
  if(world==nullptr)
    return;

  Painter p(e);
  const float scale = Gothic::interfaceScale(this);
  const auto& fntNorm = Resources::font(Resources::FontType::Normal, scale);
  const auto& fntHi   = Resources::font(Resources::FontType::Hi,     scale);
  const auto& fntRed  = Resources::font(Resources::FontType::Red,    scale);

  const int panelW = std::min(w() - int(40*scale), int(780*scale));
  const int panelH = std::min(h() - int(40*scale), int(480*scale));
  const int px     = (w() - panelW) / 2;
  const int py     = (h() - panelH) / 2;
  const int pad    = int(18*scale);
  const int lineH  = std::max(int(fntNorm.pixelSize()) + int(6*scale), int(22*scale));

  // Panel backdrop
  if(backTex!=nullptr) {
    p.setBrush(*backTex);
    p.drawRect(px, py, panelW, panelH, 0, 0, backTex->w(), backTex->h());
    } else {
    p.setBrush(Brush(Color(0.06f, 0.06f, 0.08f, 0.90f), Painter::Alpha));
    p.drawRect(px, py, panelW, panelH);
    }

  // Subtle dark scrim for legibility
  p.setBrush(Brush(Color(0.02f, 0.02f, 0.03f, 0.55f), Painter::Alpha));
  p.drawRect(px, py, panelW, panelH);

  // Header
  const std::string header = "Crafting: " + stationTitle;
  const int headerW = fntHi.textSize(header).w;
  fntHi.drawText(p, px + (panelW - headerW)/2, py + pad + int(fntHi.pixelSize()), header);

  const int contentTop    = py + pad + lineH + int(10*scale);
  const int footerH       = lineH + pad;
  const int contentH      = std::max(lineH, panelH - (contentTop - py) - footerH);
  const int leftW         = int(float(panelW - pad*3) * 0.44f);
  const int rightX        = px + pad*2 + leftW;

  // Vertical divider
  p.setBrush(Brush(Color(0.75f, 0.65f, 0.45f, 0.35f), Painter::Alpha));
  p.drawRect(px + pad + leftW + pad/2, contentTop, std::max(1, int(scale)), contentH);

  modkit::RealWorldAdapter adapter(*world);
  auto* mh = world->modHost();

  // Left pane: recipe list
  const size_t maxVisible = std::max<size_t>(1, size_t(contentH / lineH));
  if(selected < scroll)
    scroll = selected;
  if(selected >= scroll + maxVisible)
    scroll = selected - maxVisible + 1;

  for(size_t i = 0; i < maxVisible && (scroll + i) < recipes.size(); ++i) {
    const size_t idx = scroll + i;
    const auto*  rec = recipes[idx];
    const int    ry  = contentTop + int(i) * lineH;

    std::string why;
    const bool craftable = (mh!=nullptr) &&
        mh->canCraftRecipe(adapter, player->entityId(), station->entityId(), rec->id, why);

    if(idx==selected) {
      if(selTex!=nullptr) {
        p.setBrush(*selTex);
        p.drawRect(px + pad, ry, leftW, lineH, 0, 0, selTex->w(), selTex->h());
        } else {
        p.setBrush(Brush(Color(0.85f, 0.65f, 0.25f, 0.28f), Painter::Alpha));
        p.drawRect(px + pad, ry, leftW, lineH);
        }
      }

    const std::string label = (craftable ? "[+] " : "[-] ") + (rec->title.empty() ? rec->id : rec->title);
    const auto& rfnt = (idx==selected) ? fntHi : (craftable ? fntNorm : fntRed);
    rfnt.drawText(p, px + pad + int(6*scale), ry + int(rfnt.pixelSize()), label);
    }

  // Right pane: selected recipe details
  if(selected < recipes.size()) {
    const auto* rec = recipes[selected];
    int cy = contentTop + int(fntHi.pixelSize());

    fntHi.drawText(p, rightX, cy, rec->title.empty() ? rec->id : rec->title);
    cy += lineH;

    // Outputs
    for(const auto& out : rec->outputs) {
      const std::string line = "Output: " + std::to_string(out.count) + "x " + displayNameForItem(out.itemId);
      fntNorm.drawText(p, rightX, cy, line);
      cy += lineH;
      }

    cy += int(6*scale);
    fntHi.drawText(p, rightX, cy, "Ingredients:");
    cy += lineH;

    for(const auto& ing : rec->ingredients) {
      const size_t have = adapter.itemCount(player->entityId(), ing.itemId, ing.minQuality, ing.minTemperature);
      const bool   ok   = have >= ing.count;
      std::ostringstream oss;
      oss << "  " << displayNameForItem(ing.itemId) << ": " << have << "/" << ing.count;
      if(ing.minQuality.has_value())
        oss << " (Q>=" << int(std::lround(*ing.minQuality * 100.f)) << "%)";
      if(ing.minTemperature.has_value())
        oss << " (T>=" << int(std::lround(*ing.minTemperature)) << ")";
      const auto& ifnt = ok ? fntNorm : fntRed;
      ifnt.drawText(p, rightX, cy, oss.str());
      cy += lineH;
      }

    if(!rec->requiresTool.empty()) {
      const bool hasTool = adapter.itemCount(player->entityId(), rec->requiresTool) > 0;
      const std::string line = "Tool: " + displayNameForItem(rec->requiresTool) + (hasTool ? " (OK)" : " (Missing)");
      (hasTool ? fntNorm : fntRed).drawText(p, rightX, cy, line);
      cy += lineH;
      }

    cy += int(8*scale);
    std::string reason;
    const bool craftable = (mh!=nullptr) &&
        mh->canCraftRecipe(adapter, player->entityId(), station->entityId(), rec->id, reason);
    if(craftable) {
      fntHi.drawText(p, rightX, cy, "Ready to craft [Enter]");
      } else {
      fntRed.drawText(p, rightX, cy, reason.empty() ? "Cannot craft" : reason);
      }
    cy += lineH;

    if(!statusText.empty()) {
      cy += int(6*scale);
      (statusError ? fntRed : fntHi).drawText(p, rightX, cy, statusText);
      }
    }

  // Footer
  const std::string footer = "[Up/Down] Select   [Enter] Craft   [Esc] Close";
  const int footerW = fntNorm.textSize(footer).w;
  fntNorm.drawText(p, px + (panelW - footerW)/2, py + panelH - pad, footer);
  }
