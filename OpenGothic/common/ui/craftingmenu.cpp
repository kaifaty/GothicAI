#include "craftingmenu.h"

#include <Tempest/Painter>

#include <algorithm>
#include <cmath>
#include <sstream>

#include "gothic.h"
#include "modkit/contentregistry.h"
#include "modkit/modcontent.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"
#include "resources.h"
#include "utils/gthfont.h"
#include "utils/keycodec.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"

using namespace Tempest;

namespace {

std::string elideText(const GthFont& fnt, std::string_view text, int maxW) {
  if(maxW <= 0 || text.empty())
    return {};
  if(fnt.textSize(text).w <= maxW)
    return std::string(text);
  const std::string_view dots = "...";
  const int dotsW = fnt.textSize(dots).w;
  if(dotsW >= maxW)
    return std::string(dots);
  size_t lo = 0;
  size_t hi = text.size();
  while(lo < hi) {
    const size_t mid = lo + (hi - lo + 1) / 2;
    if(fnt.textSize(text.substr(0, mid)).w + dotsW <= maxW)
      lo = mid;
    else
      hi = mid - 1;
    }
  return std::string(text.substr(0, lo)) + "...";
  }

} // namespace

CraftingMenu::CraftingMenu(const KeyCodec& key)
  : keycodec(key) {
  setFocusPolicy(NoFocus);
  backTex = Resources::loadTexture("DLG_CHOICE.TGA");
  slotTex = Resources::loadTexture("INV_SLOT.TGA");
  }

void CraftingMenu::open(Npc& pl, Interactive& st) {
  player        = &pl;
  station       = &st;
  stationScheme = std::string(st.schemeName());
  stationTitle  = std::string(st.displayName());
  if(stationTitle.empty())
    stationTitle = stationScheme.empty() ? "Crafting" : stationScheme;
  selected       = 0;
  scroll         = 0;
  hoveredRecipe  = -1;
  hoveredAction  = -1;
  previewSpinDeg = 0.f;
  previewDraws   = 0;
  previewRenderer.reset();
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
  active        = false;
  hoveredRecipe = -1;
  hoveredAction = -1;
  previewRenderer.reset(true);
  recipes.clear();
  statusText.clear();
  if(player!=nullptr)
    player->setInteraction(nullptr);
  player  = nullptr;
  station = nullptr;
  Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_ESC"));
  update();
  }

void CraftingMenu::onWorldChanged() {
  close();
  previewRenderer.reset(true);
  }

void CraftingMenu::draw(Encoder<CommandBuffer>& cmd) {
  if(!active)
    return;
  previewRenderer.draw(cmd);
  }

bool CraftingMenu::benchCraftSelected() {
  if(!active)
    return false;
  craftSelected();
  return !statusError;
  }

std::string CraftingMenu::statusSummary() const {
  std::ostringstream oss;
  oss << "active=" << (active ? 1 : 0)
      << " recipes=" << recipes.size()
      << " selected=" << selected
      << " preview_draws=" << previewDraws;
  if(!statusText.empty())
    oss << " status=\"" << statusText << "\"";
  return oss.str();
  }

void CraftingMenu::tick(uint64_t dt) {
  if(!active)
    return;
  if(Gothic::inst().world()==nullptr || player==nullptr || station==nullptr) {
    close();
    return;
    }
  if(dt > 0) {
    previewSpinDeg = std::fmod(previewSpinDeg + float(dt) * 0.030f, 360.f);
    update();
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

CraftingMenu::Layout CraftingMenu::computeLayout() const {
  Layout l;
  l.scale = Gothic::interfaceScale(this);
  const auto& fntNorm = Resources::font(Resources::FontType::Normal, l.scale);
  const auto& fntHi   = Resources::font(Resources::FontType::Hi,     l.scale);

  l.panelW      = std::min(w() - int(40*l.scale), int(860*l.scale));
  l.panelH      = std::min(h() - int(40*l.scale), int(540*l.scale));
  l.px          = (w() - l.panelW) / 2;
  l.py          = (h() - l.panelH) / 2;
  l.pad         = int(22*l.scale);
  l.lineH       = std::max(int(fntNorm.pixelSize()) + int(10*l.scale), int(26*l.scale));
  l.ruleH       = std::max(1, int(l.scale));
  l.headerY     = l.py + l.pad + int(fntHi.pixelSize());
  l.headerRuleY = l.headerY + int(10*l.scale);

  l.actH        = l.lineH + int(4*l.scale);
  const int footerH = l.actH + l.lineH + int(12*l.scale);
  l.footerRuleY = l.py + l.panelH - l.pad - footerH;
  l.actY        = l.footerRuleY + int(8*l.scale);

  l.contentTop  = l.headerRuleY + int(12*l.scale);
  l.contentH    = std::max(l.lineH, l.footerRuleY - l.contentTop - int(10*l.scale));
  l.leftX       = l.px + l.pad;
  l.leftW       = int(float(l.panelW - l.pad*3) * 0.40f);
  l.rightX      = l.px + l.pad*2 + l.leftW;
  l.rightW      = std::max(int(160*l.scale), (l.px + l.panelW - l.pad) - l.rightX);
  l.maxVisible  = std::max<size_t>(1, size_t(l.contentH / l.lineH));

  const int totalBtnW = l.panelW - l.pad*2;
  const int gap       = int(14*l.scale);
  l.craftBtnW         = std::max(int(120*l.scale), (totalBtnW - gap) * 60 / 100);
  l.closeBtnW         = std::max(int(100*l.scale), totalBtnW - gap - l.craftBtnW);
  l.craftBtnX         = l.px + l.pad;
  l.closeBtnX         = l.craftBtnX + l.craftBtnW + gap;
  return l;
  }

int CraftingMenu::recipeAtPoint(int mx, int my) const {
  if(!active || recipes.empty())
    return -1;
  const Layout l = computeLayout();
  if(mx < l.leftX || mx > l.leftX + l.leftW)
    return -1;
  if(my < l.contentTop || my >= l.contentTop + int(l.maxVisible) * l.lineH)
    return -1;
  const size_t row = size_t((my - l.contentTop) / l.lineH);
  const size_t idx = scroll + row;
  if(idx >= recipes.size())
    return -1;
  return int(idx);
  }

int CraftingMenu::actionAtPoint(int mx, int my) const {
  if(!active)
    return -1;
  const Layout l = computeLayout();
  if(my < l.actY || my > l.actY + l.actH)
    return -1;
  if(mx >= l.craftBtnX && mx <= l.craftBtnX + l.craftBtnW)
    return 0;
  if(mx >= l.closeBtnX && mx <= l.closeBtnX + l.closeBtnW)
    return 1;
  return -1;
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
  Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_BROWSE"));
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
    Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_SELECT"));
    } else {
    statusText    = res.error.empty() ? "Cannot craft" : res.error;
    statusError   = true;
    statusTimerMs = 3000;
    Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_ESC"));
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

void CraftingMenu::mouseDownEvent(MouseEvent& e) {
  if(!active) {
    e.ignore();
    return;
    }
  if(e.button == Event::ButtonRight) {
    close();
    e.accept();
    return;
    }
  if(e.button == Event::ButtonLeft) {
    const int act = actionAtPoint(e.x, e.y);
    if(act == 0) {
      craftSelected();
      e.accept();
      return;
      }
    if(act == 1) {
      close();
      e.accept();
      return;
      }
    const int idx = recipeAtPoint(e.x, e.y);
    if(idx >= 0) {
      if(size_t(idx) == selected) {
        craftSelected();
        } else {
        selected = size_t(idx);
        Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_BROWSE"));
        update();
        }
      }
    }
  e.accept();
  }

void CraftingMenu::mouseMoveEvent(MouseEvent& e) {
  if(!active) {
    e.ignore();
    return;
    }
  const int nextRec = recipeAtPoint(e.x, e.y);
  const int nextAct = actionAtPoint(e.x, e.y);
  if(nextRec != hoveredRecipe || nextAct != hoveredAction) {
    hoveredRecipe = nextRec;
    hoveredAction = nextAct;
    update();
    }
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
  previewRenderer.reset();
  if(!active || player==nullptr || station==nullptr)
    return;
  auto* world = Gothic::inst().world();
  if(world==nullptr)
    return;

  Painter p(e);
  const Layout l = computeLayout();
  const float scale   = l.scale;
  const auto& fntNorm = Resources::font(Resources::FontType::Normal, scale);
  const auto& fntHi   = Resources::font(Resources::FontType::Hi,     scale);
  const auto& fntRed  = Resources::font(Resources::FontType::Red,    scale);
  const Brush ruleBrush(Color(0.72f, 0.58f, 0.36f, 0.42f), Painter::Alpha);

  // Panel backdrop (contrast veil + native Gothic II stone texture)
  if(backTex!=nullptr) {
    p.setBrush(Brush(Color(0.03f, 0.02f, 0.015f, 0.55f), Painter::Alpha));
    p.drawRect(l.px, l.py, l.panelW, l.panelH);
    p.setBrush(*backTex);
    p.drawRect(l.px, l.py, l.panelW, l.panelH, 0, 0, backTex->w(), backTex->h());
    } else {
    p.setBrush(Brush(Color(0.06f, 0.05f, 0.04f, 0.94f), Painter::Alpha));
    p.drawRect(l.px, l.py, l.panelW, l.panelH);
    }

  modkit::RealWorldAdapter adapter(*world);
  auto* mh = world->modHost();

  // Precompute craftability and max batches for every recipe once per paint.
  struct RecipeRowState {
    bool        craftable = false;
    uint32_t    batches   = 0;
    std::string reason;
    };
  std::vector<RecipeRowState> rowStates(recipes.size());
  size_t readyCount = 0;
  for(size_t i = 0; i < recipes.size(); ++i) {
    const auto* rec = recipes[i];
    auto& st = rowStates[i];
    st.craftable = (mh!=nullptr) &&
        mh->canCraftRecipe(adapter, player->entityId(), station->entityId(), rec->id, st.reason);
    if(st.craftable) {
      st.batches = modkit::maxCraftableBatches(*rec, adapter, player->entityId());
      ++readyCount;
      }
    }

  // Header
  const std::string header = "Crafting: " + stationTitle;
  const int headerW = fntHi.textSize(header).w;
  fntHi.drawText(p, l.px + (l.panelW - headerW)/2, l.headerY, header);

  const std::string readyBadge = std::to_string(readyCount) + "/" + std::to_string(recipes.size()) + " ready";
  const int readyW = fntNorm.textSize(readyBadge).w;
  (readyCount > 0 ? fntHi : fntNorm).drawText(p, l.px + l.panelW - l.pad - readyW, l.headerY, readyBadge);

  p.setBrush(ruleBrush);
  p.drawRect(l.px + l.pad, l.headerRuleY, l.panelW - l.pad*2, l.ruleH);
  p.drawRect(l.px + l.pad, l.footerRuleY, l.panelW - l.pad*2, l.ruleH);

  // Vertical divider
  p.drawRect(l.leftX + l.leftW + l.pad/2, l.contentTop, l.ruleH, l.contentH);

  // Left pane: recipe list
  if(selected < scroll)
    scroll = selected;
  if(selected >= scroll + l.maxVisible)
    scroll = selected - l.maxVisible + 1;

  for(size_t i = 0; i < l.maxVisible && (scroll + i) < recipes.size(); ++i) {
    const size_t idx = scroll + i;
    const auto*  rec = recipes[idx];
    const auto&  st  = rowStates[idx];
    const int    ry  = l.contentTop + int(i) * l.lineH;

    if(idx==selected) {
      p.setBrush(Brush(Color(0.32f, 0.23f, 0.10f, 0.50f), Painter::Alpha));
      p.drawRect(l.leftX, ry, l.leftW, l.lineH);
      p.setBrush(Brush(Color(0.88f, 0.68f, 0.30f, 0.90f), Painter::Alpha));
      p.drawRect(l.leftX, ry, std::max(2, int(3*scale)), l.lineH);
      } else if(int(idx) == hoveredRecipe) {
      p.setBrush(Brush(Color(0.22f, 0.17f, 0.10f, 0.32f), Painter::Alpha));
      p.drawRect(l.leftX, ry, l.leftW, l.lineH);
      }

    const std::string badge = st.craftable
        ? (st.batches > 0 ? ("x" + std::to_string(st.batches)) : "OK")
        : "--";
    const auto& badgeFnt = st.craftable ? (idx==selected ? fntHi : fntNorm) : fntRed;
    const int badgeW     = badgeFnt.textSize(badge).w;
    const int badgeX     = l.leftX + l.leftW - int(8*scale) - badgeW;

    const auto& rfnt     = (idx==selected) ? fntHi : (st.craftable ? fntNorm : fntRed);
    const int   titleX   = l.leftX + int(10*scale);
    const int   maxTitleW = std::max(int(40*scale), badgeX - titleX - int(8*scale));
    const std::string title = elideText(rfnt, rec->title.empty() ? rec->id : rec->title, maxTitleW);
    const int   th       = rfnt.textSize(title).h;
    const int   ty       = ry + (l.lineH + th)/2 - int(2*scale);
    rfnt.drawText(p, titleX, ty, title);
    badgeFnt.drawText(p, badgeX, ty, badge);
    }

  // Scroll hints on left pane when list exceeds viewport
  if(scroll > 0) {
    const int uw = fntHi.textSize("^").w;
    fntHi.drawText(p, l.leftX + l.leftW - uw - int(4*scale), l.contentTop + int(fntHi.pixelSize()) - int(6*scale), "^");
    }
  if(scroll + l.maxVisible < recipes.size()) {
    const int dw = fntHi.textSize("v").w;
    fntHi.drawText(p, l.leftX + l.leftW - dw - int(4*scale), l.contentTop + l.contentH - int(2*scale), "v");
    }

  // Right pane: selected recipe details
  bool selectedCraftable = false;
  if(selected < recipes.size()) {
    const auto* rec = recipes[selected];
    const auto& st  = rowStates[selected];
    selectedCraftable = st.craftable;

    const int contentBottom = l.footerRuleY - int(8*scale);
    const int statusReserve = l.lineH + int(6*scale);
    const int bodyBottom    = contentBottom - statusReserve;
    int cy = l.contentTop + int(fntHi.pixelSize());

    // Title + owner mod tag
    const std::string modTag = rec->ownerMod;
    const int modTagW = modTag.empty() ? 0 : fntNorm.textSize(modTag).w;
    const int maxRecTitleW = std::max(int(80*scale), l.rightW - (modTagW > 0 ? modTagW + int(10*scale) : 0));
    const std::string recTitle = elideText(fntHi, rec->title.empty() ? rec->id : rec->title, maxRecTitleW);
    fntHi.drawText(p, l.rightX, cy, recTitle);
    if(!modTag.empty())
      fntNorm.drawText(p, l.rightX + l.rightW - modTagW, cy, modTag);
    cy += l.lineH;

    // Outputs + 3D preview showcase
    const modkit::ItemArchetype* primaryArch = nullptr;
    if(!rec->outputs.empty())
      primaryArch = world->contentRegistry().findItem(rec->outputs.front().itemId);

    // Reserve enough vertical space for ingredients + tool so stats/description/3D preview never crowd them out.
    const size_t ingRows = 1 + rec->ingredients.size() + (rec->requiresTool.empty() ? 0 : 1);
    const int ingNeedH    = int(ingRows) * l.lineH + int(12*scale);
    const int statsLimitY = std::max(cy, bodyBottom - ingNeedH);

    // Framed 3D preview box on the upper-right of the detail pane (rendered via InventoryRenderer).
    const int previewTop  = cy - int(fntHi.pixelSize()) + int(2*scale);
    const int maxPreviewH = std::max(0, statsLimitY - previewTop - int(4*scale));
    const int previewSz   = std::min(maxPreviewH, std::clamp(int(128*scale), int(84*scale), l.rightW * 35 / 100));
    bool hasPreview       = false;
    int  previewBottom    = previewTop;
    int  metaW            = l.rightW;
    if(primaryArch != nullptr && !primaryArch->record.visual.empty() && previewSz >= int(72*scale)) {
      const int previewX = l.rightX + l.rightW - previewSz;
      const int previewY = previewTop;
      const int inset    = std::max(4, int(6*scale));
      p.setBrush(Brush(Color(0.05f, 0.04f, 0.03f, 0.72f), Painter::Alpha));
      p.drawRect(previewX, previewY, previewSz, previewSz);
      if(slotTex != nullptr) {
        p.setBrush(*slotTex);
        p.drawRect(previewX, previewY, previewSz, previewSz, 0, 0, slotTex->w(), slotTex->h());
        } else {
        p.setBrush(ruleBrush);
        p.drawRect(previewX, previewY, previewSz, l.ruleH);
        p.drawRect(previewX, previewY + previewSz - l.ruleH, previewSz, l.ruleH);
        p.drawRect(previewX, previewY, l.ruleH, previewSz);
        p.drawRect(previewX + previewSz - l.ruleH, previewY, l.ruleH, previewSz);
        }
      if(Item::drawInventoryRecord(previewRenderer, primaryArch->record,
                                   previewX + inset, previewY + inset,
                                   previewSz - inset*2, previewSz - inset*2,
                                   previewSpinDeg)) {
        ++previewDraws;
        }
      hasPreview    = true;
      previewBottom = previewY + previewSz;
      metaW         = std::max(int(120*scale), previewX - l.rightX - int(12*scale));
      }

    const int metaColW = hasPreview ? metaW : l.rightW;

    for(size_t oi = 0; oi < rec->outputs.size() && cy <= statsLimitY; ++oi) {
      const auto& out = rec->outputs[oi];
      const int availW = metaColW;
      std::string line = (oi == 0 ? "Output: " : "        ")
                         + std::to_string(out.count) + "x " + displayNameForItem(out.itemId);
      std::string cat;
      if(oi == 0 && primaryArch != nullptr)
        cat = modkit::itemCategoryLabel(primaryArch->record);
      const std::string catChip = cat;
      const int catW = catChip.empty() ? 0 : fntHi.textSize(catChip).w;
      if(!catChip.empty() && availW > catW + int(110*scale)) {
        fntNorm.drawText(p, l.rightX, cy, elideText(fntNorm, line, availW - catW - int(8*scale)));
        fntHi.drawText(p, l.rightX + availW - catW, cy, catChip);
        } else {
        fntNorm.drawText(p, l.rightX, cy, elideText(fntNorm, line, availW));
        if(!catChip.empty() && cy + l.lineH <= statsLimitY) {
          cy += l.lineH - int(2*scale);
          fntHi.drawText(p, l.rightX, cy, catChip);
          }
        }
      cy += l.lineH;
      }

    // Output item stats (damage, range, protection, requirements, custom text/props, value)
    if(primaryArch != nullptr) {
      const auto statRows = modkit::collectItemStatRows(*primaryArch);
      for(const auto& sr : statRows) {
        if(cy > statsLimitY)
          break;
        const int availW = metaColW;
        if(!sr.value.empty()) {
          const int vw = fntHi.textSize(sr.value).w;
          const int maxLblW = std::max(int(50*scale), availW - vw - int(10*scale));
          fntNorm.drawText(p, l.rightX, cy, elideText(fntNorm, sr.label, maxLblW));
          fntHi.drawText(p, l.rightX + availW - vw, cy, sr.value);
          } else {
          fntNorm.drawText(p, l.rightX, cy, elideText(fntNorm, sr.label, availW));
          }
        cy += l.lineH - int(2*scale);
        }

      if(hasPreview)
        cy = std::max(cy, previewBottom + int(fntNorm.pixelSize()) + int(6*scale));

      if(!primaryArch->record.description.empty() && cy <= statsLimitY) {
        const int descBaseY = cy + int(4*scale);
        const int descTop   = descBaseY - int(fntNorm.pixelSize());
        const auto sz       = fntNorm.textSize(l.rightW, primaryArch->record.description);
        const int availH    = std::max(0, statsLimitY - descTop);
        if(availH >= int(fntNorm.pixelSize())) {
          const int drawH = std::min(sz.h, availH);
          fntNorm.drawText(p, l.rightX, descBaseY, l.rightW, drawH,
                           primaryArch->record.description, AlignLeft | AlignTop);
          cy = descTop + drawH + int(fntHi.pixelSize()) + int(6*scale);
          }
        }
      }

    if(hasPreview)
      cy = std::max(cy, previewBottom + int(fntHi.pixelSize()) + int(6*scale));

    // Ingredients & tool section
    if(cy <= bodyBottom) {
      cy += int(4*scale);
      p.setBrush(ruleBrush);
      p.drawRect(l.rightX, cy - int(fntHi.pixelSize()) - int(2*scale), l.rightW, l.ruleH);
      fntHi.drawText(p, l.rightX, cy, "Ingredients:");
      cy += l.lineH;

      for(const auto& ing : rec->ingredients) {
        if(cy > bodyBottom)
          break;
        const size_t have = adapter.itemCount(player->entityId(), ing.itemId, ing.minQuality, ing.minTemperature);
        const bool   ok   = have >= ing.count;
        std::ostringstream leftOss;
        leftOss << displayNameForItem(ing.itemId);
        if(ing.minQuality.has_value())
          leftOss << " (Q>=" << int(std::lround(*ing.minQuality * 100.f)) << "%)";
        if(ing.minTemperature.has_value())
          leftOss << " (T>=" << int(std::lround(*ing.minTemperature)) << ")";
        const std::string countStr = std::to_string(have) + " / " + std::to_string(ing.count);
        const auto& ifnt = ok ? fntNorm : fntRed;
        const int countW = ifnt.textSize(countStr).w;
        const int maxNameW = std::max(int(60*scale), l.rightW - countW - int(10*scale));
        ifnt.drawText(p, l.rightX + int(6*scale), cy, elideText(ifnt, leftOss.str(), maxNameW));
        ifnt.drawText(p, l.rightX + l.rightW - countW, cy, countStr);
        cy += l.lineH;
        }

      if(!rec->requiresTool.empty() && cy <= bodyBottom) {
        const bool hasTool = adapter.itemCount(player->entityId(), rec->requiresTool) > 0;
        const std::string toolRight = hasTool ? "OK" : "Missing";
        const auto& tfnt = hasTool ? fntNorm : fntRed;
        const int rw = tfnt.textSize(toolRight).w;
        const int maxToolW = std::max(int(60*scale), l.rightW - rw - int(10*scale));
        tfnt.drawText(p, l.rightX + int(6*scale), cy,
                      elideText(tfnt, "Tool: " + displayNameForItem(rec->requiresTool), maxToolW));
        tfnt.drawText(p, l.rightX + l.rightW - rw, cy, toolRight);
        cy += l.lineH;
        }
      }

    // Bottom status / readiness line in right pane (always pinned cleanly above footer rule)
    const int statusY = contentBottom - int(4*scale);
    if(!statusText.empty()) {
      const auto& sfnt = statusError ? fntRed : fntHi;
      sfnt.drawText(p, l.rightX, statusY, elideText(sfnt, statusText, l.rightW));
      } else if(!st.craftable) {
      const std::string msg = st.reason.empty() ? "Cannot craft" : st.reason;
      fntRed.drawText(p, l.rightX, statusY, elideText(fntRed, msg, l.rightW));
      } else if(st.batches > 1) {
      fntHi.drawText(p, l.rightX, statusY,
                     "Ready to craft (up to " + std::to_string(st.batches) + "x)");
      } else {
      fntHi.drawText(p, l.rightX, statusY, "Ready to craft");
      }
    }

  // Action bar: Craft + Close buttons
  const int btnTextBaseOff = (l.actH + int(fntNorm.pixelSize())) / 2 - int(2*scale);
  auto drawButton = [&](int bx, int bw, std::string_view label, bool primary, bool enabled, bool hovered) {
    if(primary && enabled) {
      p.setBrush(Brush(Color(hovered ? 0.42f : 0.32f, hovered ? 0.30f : 0.23f, 0.10f, 0.65f), Painter::Alpha));
      p.drawRect(bx, l.actY, bw, l.actH);
      p.setBrush(Brush(Color(0.88f, 0.68f, 0.30f, 0.92f), Painter::Alpha));
      p.drawRect(bx, l.actY, std::max(2, int(3*scale)), l.actH);
      } else if(hovered) {
      p.setBrush(Brush(Color(0.24f, 0.19f, 0.13f, 0.55f), Painter::Alpha));
      p.drawRect(bx, l.actY, bw, l.actH);
      } else {
      p.setBrush(Brush(Color(0.14f, 0.11f, 0.08f, 0.42f), Painter::Alpha));
      p.drawRect(bx, l.actY, bw, l.actH);
      }
    const auto& bf = !enabled ? fntRed : (primary || hovered ? fntHi : fntNorm);
    const int lw = bf.textSize(label).w;
    bf.drawText(p, bx + (bw - lw)/2, l.actY + btnTextBaseOff, label);
    };

  drawButton(l.craftBtnX, l.craftBtnW, "Craft (Enter)", true, selectedCraftable, hoveredAction == 0);
  drawButton(l.closeBtnX, l.closeBtnW, "Close (Esc)", false, true, hoveredAction == 1);

  // Footer hint
  const std::string footer = "Up/Down: Select    Enter / Click: Craft    Esc / RClick: Close";
  const auto footerSz = fntNorm.textSize(footer);
  fntNorm.drawText(p, l.px + (l.panelW - footerSz.w)/2, l.py + l.panelH - l.pad + int(2*scale), footer);
  }
