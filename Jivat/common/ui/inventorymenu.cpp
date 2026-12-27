#include "inventorymenu.h"

#include <Tempest/Painter>
#include <Tempest/SoundEffect>

#include "utils/string_frm.h"
#include "world/objects/npc.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/world.h"
#include "utils/gthfont.h"
#include "utils/keycodec.h"
#include "game/gamehost.h"
#include "game/gamerules.h"
#include "modkit/contentregistry.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"
#include "settings.h"
#include "resources.h"
#include "ui/moduirenderer.h"
#include "world/benchhooks.h"

using namespace Tempest;

struct InventoryMenu::Page {
  Page()=default;
  Page(const Page&)=delete;
  virtual ~Page()=default;

  size_t                      size() const {
    if(is(nullptr))
      return 0;
    size_t ret = 0;
    auto it = iterator();
    while(it.isValid()) {
      ret++;
      ++it;
      }
    return ret;
    }
  Inventory::Iterator         get(size_t id) const {
    auto it = iterator();
    for(size_t i=0; i<id && it.isValid(); ++i)
      ++it;
    return it;
    }

  virtual bool                is(const Inventory* i) const { return i==nullptr; }
  virtual Inventory::Iterator iterator() const { throw std::runtime_error("index out of range");  }
  };

struct InventoryMenu::InvPage : InventoryMenu::Page {
  InvPage(const Inventory& i):inv(i){}

  bool                is(const Inventory* i) const override { return &inv==i; }
  Inventory::Iterator iterator() const override {
    return inv.iterator(Inventory::T_Inventory);
    }

  const Inventory& inv;
  };

struct InventoryMenu::TradePage : InventoryMenu::Page {
  TradePage(const Inventory& i):inv(i){}

  bool                is(const Inventory* i) const override { return &inv==i; }
  Inventory::Iterator iterator() const override {
    return inv.iterator(Inventory::T_Trade);
    }

  const Inventory& inv;
  };

struct InventoryMenu::RansackPage : InventoryMenu::Page {
  RansackPage(const Inventory& i):inv(i){}

  bool                is(const Inventory* i) const override { return &inv==i; }
  Inventory::Iterator iterator() const override {
    return inv.iterator(Inventory::T_Ransack);
    }

  const Inventory& inv;
  };

InventoryMenu::InventoryMenu(const KeyCodec& key)
  :keycodec(key) {
  slot = Resources::loadTexture("INV_SLOT.TGA");
  selT = Resources::loadTexture("INV_SLOT_HIGHLIGHTED.TGA");
  selU = Resources::loadTexture("INV_SLOT_EQUIPPED.TGA");
  tex  = Resources::loadTexture("INV_BACK.TGA"); // INV_TITEL.TGA

  int invMaxColumns = Settings::getI("GAME","invMaxColumns");
  if(invMaxColumns>0)
    columsCount = size_t(invMaxColumns); else
    columsCount = 5;

  if(const auto* reg = GameHost::inst().activeUiRegistry();
     const auto* scr = reg ? reg->findUiScreen("gothic:inventory") : nullptr) {
    if(!scr->disabled) {
    for(const auto& n : scr->root) {
      if(n.kind == modkit::UiNodeKind::ItemGrid &&
         (n.gridSource == "player_inv" || n.gridSource == "player.inventory" || n.bind == "inv.player") &&
         n.columns > 0) {
        columsCount = size_t(n.columns);
        break;
        }
      }
      }
    }

  setFocusPolicy(NoFocus);
  setCursorShape(CursorShape::Hidden);
  takeTimer.timeout.bind(this,&InventoryMenu::onTakeStuff);
  }

InventoryMenu::~InventoryMenu() {
  }

void InventoryMenu::close() {
  if(state!=State::Closed) {
    if(state==State::Trade)
      GameHost::inst().emitGlobalSound("TRADE_CLOSE"); else
      GameHost::inst().emitGlobalSound("INV_CLOSE");
    }
  renderer.reset(true);
  takeTimer.stop();
  state  = State::Closed;
  }

void InventoryMenu::open(Npc &pl) {
  if(pl.isDown() || pl.isLiveRagdollFall() || pl.isMonster() || pl.isInAir() || pl.isSlide() || (pl.interactive()!=nullptr))
    return;
  if(pl.bodyStateMasked()==BS_UNCONSCIOUS || pl.bodyStateMasked()==BS_LIE)
    return;
  if(pl.weaponState()!=WeaponState::NoWeapon) {
    pl.stopAnim("");
    pl.closeWeapon(false);
    }
  state  = State::Equip;
  player = &pl;
  trader = nullptr;
  chest  = nullptr;
  page   = 0;
  pagePl .reset(new InvPage  (pl.inventory()));
  pageOth.reset();
  adjustScroll();
  update();

  GameHost::inst().emitGlobalSound("INV_OPEN");
  //GameHost::inst().emitGlobalSound("INV_CHANGE");
  }

void InventoryMenu::trade(Npc &pl, Npc &tr) {
  if(pl.isDown() || pl.isLiveRagdollFall())
    return;
  state  = State::Trade;
  player = &pl;
  trader = &tr;
  chest  = nullptr;
  page   = 0;
  pagePl .reset(new InvPage  (pl.inventory()));
  pageOth.reset(new TradePage(tr.inventory()));
  adjustScroll();
  update();
  GameHost::inst().emitGlobalSound("TRADE_OPEN");
  }

bool InventoryMenu::ransack(Npc &pl, Npc &tr) {
  if(pl.isDown() || pl.isLiveRagdollFall())
    return false;
  auto it = tr.inventory().iterator(Inventory::T_Ransack);
  if(!it.isValid())
    return false;
  state  = State::Ransack;
  player = &pl;
  trader = &tr;
  chest  = nullptr;
  page   = 0;
  pagePl .reset(new InvPage    (pl.inventory()));
  pageOth.reset(new RansackPage(tr.inventory()));
  adjustScroll();
  update();
  GameHost::inst().emitGlobalSound("INV_OPEN");
  if(Bench::ragdollLootOpened(pl,tr))
    close();
  return true;
  }

void InventoryMenu::open(Npc &pl, Interactive &ch) {
  if(pl.isDown() || pl.isLiveRagdollFall())
    return;
  const bool needToPicklock = ch.needToLockpick(pl);
  if(!pl.setInteraction(&ch))
    return;

  if(needToPicklock && !ch.isCracked()) {
    state = State::LockPicking;
    } else {
    state = State::Chest;
    }

  player = &pl;
  trader = nullptr;
  chest  = &ch;
  page   = 0;
  pagePl .reset(new InvPage(pl.inventory()));
  pageOth.reset(new InvPage(ch.inventory()));
  adjustScroll();
  update();
  }

InventoryMenu::State InventoryMenu::isOpen() const {
  return state;
  }

bool InventoryMenu::isActive() const {
  return state!=State::Closed;
  }

void InventoryMenu::onWorldChanged() {
  close();
  player = nullptr;
  trader = nullptr;
  chest  = nullptr;
  }

void InventoryMenu::tick(uint64_t /*dt*/) {
  if(player!=nullptr && (player->isDown() || player->isLiveRagdollFall() || player->bodyStateMasked()==BS_UNCONSCIOUS)) {
    close();
    return;
    }

  if(state==State::LockPicking) {
    if(chest->isCracked()) {
      state = State::Chest;
      return;
      }
    }

  if(state==State::Ransack) {
    if(trader==nullptr){
      close();
      return;
      }

    if(!trader->isDown()) {
      close();
      return;
      }

    auto it = trader->inventory().iterator(Inventory::T_Ransack);
    if(!it.isValid())
      close();
    }

  if(state==State::Closed) {
    if(player!=nullptr){
      if(!player->setInteraction(nullptr))
         return;
      player = nullptr;
      chest  = nullptr;
      }

    page = 0;
    renderer.reset();
    pagePl .reset();
    pageOth.reset();
    update();
    }
  }

void InventoryMenu::processMove(KeyEvent& e) {
  auto key = keycodec.tr(e);
  if(key==KeyCodec::Forward)
    moveUp();
  else if(key==KeyCodec::Back)
    moveDown();
  else if(key==KeyCodec::Left || key==KeyCodec::RotateL)
    moveLeft(true);
  else if(key==KeyCodec::Right || key==KeyCodec::RotateR)
    moveRight(true);
  }

void InventoryMenu::moveLeft(bool usePage) {
  auto&        sel  = activePageSel();
  const size_t cols = activeCols();

  if(usePage && sel.sel%cols==0 && page>0)
    page--;
  else if(sel.sel>0)
    sel.sel--;
  }

void InventoryMenu::moveRight(bool usePage) {
  auto&        pg     = activePage();
  auto&        sel    = activePageSel();
  const size_t cols   = activeCols();
  const size_t pCount = pagesCount();

  if(usePage && ((sel.sel+1u)%cols==0 || sel.sel+1u==pg.size() || pg.size()==0) && page+1u<pCount)
    page++;
  else if(sel.sel+1<pg.size())
    sel.sel++;
  }

void InventoryMenu::moveUp() {
  auto&        sel  = activePageSel();
  const size_t cols = activeCols();

  if(sel.sel>=cols)
    sel.sel -= cols;
  else
    moveLeft(false);
  }

void InventoryMenu::moveDown() {
  auto&        pg   = activePage();
  auto&        sel  = activePageSel();
  const size_t cols = activeCols();

  if(sel.sel+cols<pg.size())
    sel.sel += cols;
  else
    moveRight(false);
  }

void InventoryMenu::keyDownEvent(KeyEvent &e) {
  if(state==State::Closed || state==State::LockPicking){
    e.ignore();
    return;
    }

  processMove(e);

  if(keycodec.tr(e)==KeyCodec::Jump) {
    lootMode = LootMode::Stack;
    takeTimer.start(200);
    onTakeStuff();
    }
  else if (keycodec.tr(e)==KeyCodec::ActionGeneric || e.key==KeyEvent::K_Return) {
    onItemAction(Item::NSLOT);
    }
  else if((KeyEvent::K_3<=e.key && e.key<=KeyEvent::K_9) || e.key==KeyEvent::K_0) {
    uint8_t slot = 10;
    if((KeyEvent::K_3<=e.key && e.key<=KeyEvent::K_9))
      slot = uint8_t(e.key-KeyEvent::K_0);
    onItemAction(slot);
    }
  else if(e.key==KeyEvent::K_ESCAPE || keycodec.tr(e)==KeyCodec::Inventory){
    close();
    }
  else if(e.key==KeyEvent::K_Space) {
    lootMode = LootMode::Normal;
    takeTimer.start(200);
    onTakeStuff();
    }
  else if(e.key==KeyEvent::K_Z) {
    lootMode = LootMode::Ten;
    takeTimer.start(200);
    onTakeStuff();
    }
  else if(e.key==KeyEvent::K_X) {
    lootMode = LootMode::Hundred;
    takeTimer.start(200);
    onTakeStuff();
    }

  adjustScroll();
  update();
  }

void InventoryMenu::keyRepeatEvent(KeyEvent& e) {
  if(state==State::LockPicking || state==State::Closed)
    return;
  processMove(e);
  adjustScroll();
  update();
  }

void InventoryMenu::keyUpEvent(KeyEvent&) {
  takeTimer.stop();
  lootMode = LootMode::Normal;
  }

void InventoryMenu::mouseDownEvent(MouseEvent &e) {
  if(player==nullptr || state==State::Closed) {
    e.ignore();
    return;
    }

  if(state==State::LockPicking)
    return;

  if (e.button==MouseEvent::ButtonLeft)
    onItemAction(Item::NSLOT);
  else if (e.button==MouseEvent::ButtonRight)
    close();

  adjustScroll();
  }

void InventoryMenu::mouseUpEvent(MouseEvent&) {
  takeTimer.stop();
  takeCount=0;
  }

void InventoryMenu::mouseWheelEvent(MouseEvent &e) {
  if(state==State::Closed) {
    e.ignore();
    return;
    }

  if(state==State::LockPicking)
    return;

  scrollDelta += e.delta;
  if(scrollDelta>0) {
    for(int i=0;i<scrollDelta/120;++i)
      moveUp();
    scrollDelta %= 120;
    } else {
    for(int i=0;i<-scrollDelta/120;++i)
      moveDown();
    scrollDelta %= 120;
    }
  adjustScroll();
  }

bool InventoryMenu::isOtherActive() const noexcept {
  return pageOth!=nullptr && page==0;
  }

size_t InventoryMenu::activeCols() const noexcept {
  return std::max<size_t>(1, isOtherActive() ? otherColsCount : columsCount);
  }

size_t InventoryMenu::activeRows() const {
  return rowsCount(isOtherActive());
  }

size_t InventoryMenu::rowsCount(bool other) const {
  const size_t cached = other ? cachedOtherVisRows : cachedVisRows;
  if(cached > 0)
    return cached;
  int iy=30+34+70;
  return std::max<size_t>(1, size_t((h()-iy-infoHeight()-20)/std::max(1, slotSize().h)));
  }

void InventoryMenu::paintEvent(PaintEvent &e) {
  if(player==nullptr || state==State::Closed)
    return;
  renderer.reset();
  if(state==State::LockPicking)
    return;

  Painter p(e);
  drawAll(p,*player,DrawPass::Back);
  }

void InventoryMenu::paintNumOverlay(PaintEvent& e) {
  if(player==nullptr || state==State::Closed || state==State::LockPicking)
    return;

  Painter p(e);
  drawAll(p,*player,DrawPass::Front);
  }

Size InventoryMenu::slotSize() const {
  const float scale = GameHost::inst().widgetInterfaceScale(this);
  const float cell  = float(Settings::options().inventoryCellSize);
  return Size(int(cell*scale),int(cell*scale));
  }

int InventoryMenu::infoHeight() const {
  const float scale = GameHost::inst().widgetInterfaceScale(this);
  return (Item::MAX_UI_ROWS+2)*int(float(Resources::font(scale).pixelSize()))+int(scale*10)/*padding bottom*/;
  }

size_t InventoryMenu::pagesCount() const {
  if(state==State::Chest || state==State::Trade)
    return 2;
  return 1;
  }

const InventoryMenu::Page &InventoryMenu::activePage() {
  if(pageOth!=nullptr)
    return *(page==0 ? pageOth : pagePl);
  if(pagePl)
    return *pagePl;

  static Page n;
  return n;
  }

InventoryMenu::PageLocal &InventoryMenu::activePageSel() {
  if(pageOth!=nullptr)
    return (page==0 ? pageLocal[0] : pageLocal[1]);
  return pageLocal[1];
  }
  
void InventoryMenu::onItemAction(uint8_t slotHint) {
  auto& page = activePage();
  auto& sel  = activePageSel();

  auto it = page.get(sel.sel);
  if(!it.isValid())
    return;

  if(state==State::Equip) {
    const modkit::ItemUid uid = it->uid();
    if(it.isEquipped() && slotHint==Item::NSLOT) {
      player->unequipItemByUid(uid);
      } else {
      player->useItemByUid(uid,slotHint,false);
      auto it2 = page.get(sel.sel);
      if((!it2.isValid() || it2->uid()!=uid) && sel.sel>0)
        --sel.sel;
      }
    }
  else if(state==State::Chest || state==State::Trade || state==State::Ransack) {
    lootMode = LootMode::Normal;
    takeTimer.start(200);
    onTakeStuff();
    }
  }

void InventoryMenu::onTakeStuff() { 
  size_t itemCount = 0;
  auto& page = activePage();
  auto& sel  = activePageSel();
  if(sel.sel >= page.size())
    return;
  auto it = page.get(sel.sel);
  if(lootMode==LootMode::Normal) {
    ++takeCount;
    itemCount = uint32_t(std::pow(10,takeCount / 10));
    if(it.count() <= itemCount) {
      itemCount = uint32_t(it.count());
      takeCount = 0;
      }
    }
  else if(lootMode==LootMode::Stack) {
    itemCount = it.count();
    }
  else if(lootMode==LootMode::Ten) {
    itemCount = 10;
    }
  else if(lootMode==LootMode::Hundred) {
    itemCount = 100;
    }

  if(it.count() < itemCount) {
    itemCount = it.count();
    }

  const modkit::ItemUid uid = it->uid();
  if(state==State::Chest) {
    if(page.is(&player->inventory())) {
      player->moveItemByUid(uid,*chest,itemCount);
      } else {
      player->addItemByUid (uid,*chest,itemCount);
      }
    }
  else if(state==State::Trade) {
    if(page.is(&player->inventory())) {
      player->sellItemByUid(uid,*trader,itemCount);
      } else {
      player->buyItemByUid (uid,*trader,itemCount);
      }
    }
  else if(state==State::Ransack) {
    if(page.is(&trader->inventory())) {
      player->addItemByUid(uid,*trader,itemCount);
      }
    }
  else if(state==State::Equip) {
    player->dropItemByUid(uid,itemCount);
    }
  adjustScroll();
  }

void InventoryMenu::adjustScroll() {
  auto&        page   = activePage();
  auto&        sel    = activePageSel();
  const size_t cols   = activeCols();
  const size_t hcount = activeRows();
  sel.sel = std::min(sel.sel, std::max<size_t>(page.size(),1)-1);
  while(sel.sel<sel.scroll*cols) {
    if(sel.scroll<=1){
      sel.scroll=0;
      return;
      }
    sel.scroll-=1;
    }

  while(sel.sel>=(sel.scroll+hcount)*cols) {
    sel.scroll+=1;
    }
  }

void InventoryMenu::drawAll(Painter &p, Npc &player, DrawPass pass) {
  if(state==State::LockPicking)
    return;

  const auto* reg = GameHost::inst().activeUiRegistry();
  const auto* scr = reg ? reg->findUiScreen("gothic:inventory") : nullptr;
  if(scr == nullptr || scr->disabled) {
    const int padd = 43;
    const int iy   = 30 + 34 + 70;
    const int wcount = int(columsCount);
    const int hcount = int(rowsCount());
    if(chest != nullptr) {
      if(pass == DrawPass::Back)
        drawHeader(p, chest->displayName(), padd, 70);
      drawItems(p, pass, *pageOth, pageLocal[0], padd, iy, wcount, hcount);
      }
    if(trader != nullptr) {
      if(pass == DrawPass::Back)
        drawHeader(p, trader->displayName(), padd, 70);
      drawItems(p, pass, *pageOth, pageLocal[0], padd, iy, wcount, hcount);
      }
    if(state != State::Ransack) {
      if(pass == DrawPass::Back)
        drawGold(p, player, w() - padd - 2 * slotSize().w, 70);
      drawItems(p, pass, *pagePl, pageLocal[1], w() - padd - wcount * slotSize().w, iy, wcount, hcount);
      }
    if(pass == DrawPass::Back)
      drawInfo(p);
    return;
    }

  const float scale = GameHost::inst().widgetInterfaceScale(this);
  const std::string_view locale = ModUiRenderer::defaultLocale();

  const modkit::UiThemeDef* invThemeRaw = reg->findUiTheme("gothic:inventory");
  const modkit::UiThemeDef* invTheme    = (invThemeRaw != nullptr && !invThemeRaw->disabled) ? invThemeRaw : nullptr;
  const bool hasExplicitScreenTheme     = !scr->themeId.empty() && scr->themeId != "gothic:default";
  const modkit::UiThemeDef* resolved    = ModUiRenderer::resolveTheme(reg, scr->ownerMod, "inventory", scr->themeId);
  const modkit::UiThemeDef* theme       = hasExplicitScreenTheme
      ? resolved
      : (invTheme != nullptr ? invTheme : resolved);

  const Texture2d* effBackTex = tex;
  if(hasExplicitScreenTheme && theme != nullptr && !theme->disabled && !theme->panelBackTex.empty())
    effBackTex = Resources::loadTexture(theme->panelBackTex);
  else if(invTheme != nullptr && !invTheme->panelBackTex.empty())
    effBackTex = Resources::loadTexture(invTheme->panelBackTex);
  else if(!scr->backTex.empty())
    effBackTex = Resources::loadTexture(scr->backTex);
  else if(theme != nullptr && !theme->disabled && !theme->panelBackTex.empty())
    effBackTex = Resources::loadTexture(theme->panelBackTex);
  if(effBackTex == nullptr)
    effBackTex = tex;

  const Texture2d* effSlotTex = (theme != nullptr && !theme->disabled && !theme->slotTex.empty())
      ? Resources::loadTexture(theme->slotTex)
      : slot;
  if(effSlotTex == nullptr)
    effSlotTex = slot;

  const Texture2d* effSelTex = (theme != nullptr && !theme->disabled && !theme->selectionTex.empty())
      ? Resources::loadTexture(theme->selectionTex)
      : selT;
  if(effSelTex == nullptr)
    effSelTex = selT;

  const auto& fntNorm = (theme != nullptr && !theme->disabled && !theme->fontNormal.empty())
      ? Resources::font(theme->fontNormal, Resources::FontType::Normal, scale)
      : Resources::font(scale);

  modkit::UiScreenDef renderScreen = *scr;
  // Screen-wide backdrop texture is applied per panel/grid rather than full-screen stretch.
  renderScreen.backTex.clear();
  if(renderScreen.bounds.coordMode == modkit::UiCoordMode::LogicalPx &&
     renderScreen.bounds.w > 0.f && renderScreen.bounds.h > 0.f) {
    const float rw = renderScreen.bounds.w;
    const float rh = renderScreen.bounds.h;
    auto normNodes = [&](auto& self, std::vector<modkit::UiNode>& nodes) -> void {
      for(auto& n : nodes) {
        if(n.rect.hasRect && n.rect.coordMode == modkit::UiCoordMode::LogicalPx) {
          n.rect.x /= rw;
          n.rect.y /= rh;
          n.rect.w /= rw;
          n.rect.h /= rh;
          n.rect.coordMode = modkit::UiCoordMode::Normalized;
          }
        if(!n.children.empty())
          self(self, n.children);
        }
      };
    normNodes(normNodes, renderScreen.root);
    renderScreen.bounds.x = 0.f;
    renderScreen.bounds.y = 0.f;
    renderScreen.bounds.w = 1.f;
    renderScreen.bounds.h = 1.f;
    renderScreen.bounds.coordMode = modkit::UiCoordMode::Normalized;
    }

  auto isOtherGrid = [](const modkit::UiNode& node) {
    return node.gridSource == "other_inv" || node.bind == "inv.other";
    };

  size_t otherCols = columsCount;
  for(const auto& n : renderScreen.root) {
    if(n.kind != modkit::UiNodeKind::ItemGrid || n.columns <= 0)
      continue;
    if(n.gridSource == "player_inv" || n.gridSource == "player.inventory" || n.bind == "inv.player")
      columsCount = size_t(n.columns);
    else if(isOtherGrid(n))
      otherCols = size_t(n.columns);
    }
  otherColsCount = otherCols;

  auto* wld = GameHost::inst().activeWorld();
  const auto currency = wld ? wld->rules().currencyName() : std::string_view{};
  std::string goldStr;
  if(!currency.empty())
    goldStr = std::string(currency) + " : " + std::to_string(int(player.inventory().goldCount()));
  const std::string otherTitle = chest != nullptr
      ? std::string(chest->displayName())
      : (trader != nullptr ? std::string(trader->displayName()) : std::string{});

  ModUiRenderer::UiDataResolver resolver;
  resolver.getBool = [&](std::string_view key, bool& out) -> bool {
    if(key == "inv.has_other")   { out = (pageOth != nullptr && (chest != nullptr || trader != nullptr)); return true; }
    if(key == "inv.show_player") { out = (state != State::Ransack); return true; }
    return false;
    };
  resolver.getString = [&](std::string_view key, std::string& out) -> bool {
    if(key == "inv.other_title") { out = otherTitle; return true; }
    if(key == "inv.gold" || key == "inventory.gold") { out = goldStr; return true; }
    if(key == "inventory.info_title" || key == "inventory.info_stats") { out.clear(); return true; }
    return false;
    };
  resolver.getItemGrid = [&](std::string_view sourceKey, ModUiRenderer::ItemGridInfo& out) -> bool {
    const bool other = (sourceKey == "other_inv" || sourceKey == "inv.other");
    const Page* pg = other ? pageOth.get() : pagePl.get();
    if(pg == nullptr) {
      out.active = false;
      return true;
      }
    const PageLocal& loc = other ? pageLocal[0] : pageLocal[1];
    out.active       = (state != State::LockPicking);
    out.columns      = int32_t(other ? otherCols : columsCount);
    out.scrollRow    = int32_t(loc.scroll);
    out.totalSlots   = int32_t(pg->size());
    out.selectedSlot = (&activePage() == pg) ? int32_t(loc.sel) : -1;
    return true;
    };

  bool paintedOtherBg  = false;
  bool paintedPlayerBg = false;

  ModUiRenderer::SystemPaintHooks hooks;
  hooks.paintItemGridSlot = [&](Painter& gp, ModUiRenderer::DrawPass dp,
                                const modkit::UiNode& node, int slotIdx,
                                int sx, int sy, int cw, int ch) -> bool {
    const bool other = isOtherGrid(node);
    const Page* pg = other ? pageOth.get() : pagePl.get();
    if(pg == nullptr)
      return true;
    const PageLocal& loc = other ? pageLocal[0] : pageLocal[1];

    const int cols = std::max(1, node.columns > 0 ? int(node.columns) : int(other ? otherCols : columsCount));
    const int gap  = (node.gap >= 0) ? int(float(node.gap) * scale) : std::max(1, int(4 * scale));
    const Rect nr  = ModUiRenderer::resolveNodeRect(node, 0, 0, w(), h(), scale);
    const int visR = std::max(1, (nr.h + gap) / std::max(1, ch + gap));
    if(other)
      cachedOtherVisRows = size_t(visR);
    else
      cachedVisRows = size_t(visR);

    const bool firstDrawn = (slotIdx == int(loc.scroll) * cols);
    if(firstDrawn && dp == ModUiRenderer::DrawPass::Back && effBackTex != nullptr) {
      bool& bgFlag = other ? paintedOtherBg : paintedPlayerBg;
      if(!bgFlag) {
        bgFlag = true;
        const int gw = cols * cw + std::max(0, cols - 1) * gap;
        const int gh = visR * ch + std::max(0, visR - 1) * gap;
        gp.setBrush(*effBackTex);
        gp.drawRect(sx, sy, gw, gh, 0, 0, effBackTex->w(), effBackTex->h());
        }
      }

    if(dp == ModUiRenderer::DrawPass::Back && effSlotTex != nullptr) {
      gp.setBrush(*effSlotTex);
      gp.drawRect(sx, sy, cw, ch, 0, 0, effSlotTex->w(), effSlotTex->h());
      }

    auto it = pg->get(size_t(slotIdx));
    if(it.isValid() || (slotIdx == 0 && dp == ModUiRenderer::DrawPass::Back)) {
      const DrawPass slotPass = (dp == ModUiRenderer::DrawPass::Front) ? DrawPass::Front : DrawPass::Back;
      drawSlot(gp, slotPass, it, *pg, loc, sx, sy, cw, ch, size_t(slotIdx), effSlotTex, effSelTex);
      }
    return true;
    };

  std::vector<modkit::UiNode> filteredRoot;
  filteredRoot.reserve(renderScreen.root.size());
  for(const auto& node : renderScreen.root) {
    if(node.bind == "inventory.info_title" || node.bind == "inventory.info_stats" ||
       node.bind == "inventory.panel")
      continue;
    if(node.bind == "inv.selected_tooltip" || node.bind == "inventory.info_panel") {
      if(pass == DrawPass::Back) {
        const Rect nr = ModUiRenderer::resolveNodeRect(node, 0, 0, w(), h(), scale);
        drawInfoAt(p, nr.x, nr.y, nr.w, nr.h, effBackTex, fntNorm);
        }
      continue;
      }
    if(node.bind == "inv.other_title" || node.bind == "inv.gold" || node.bind == "inventory.gold") {
      const bool vis = (node.bind == "inv.other_title")
          ? (pageOth != nullptr && (chest != nullptr || trader != nullptr))
          : (state != State::Ransack && !goldStr.empty());
      if(vis && pass == DrawPass::Back) {
        const Rect nr = ModUiRenderer::resolveNodeRect(node, 0, 0, w(), h(), scale);
        const std::string lbl = (node.bind == "inv.other_title") ? otherTitle : goldStr;
        if(effBackTex != nullptr) {
          p.setBrush(*effBackTex);
          p.drawRect(nr.x, nr.y, nr.w, nr.h, 0, 0, effBackTex->w(), effBackTex->h());
          }
        if(effSlotTex != nullptr) {
          p.setBrush(*effSlotTex);
          p.drawRect(nr.x, nr.y, nr.w, nr.h, 0, 0, effSlotTex->w(), effSlotTex->h());
          }
        const int tw = fntNorm.textSize(lbl).w;
        const int th = fntNorm.textSize(lbl).h;
        fntNorm.drawText(p, nr.x + (nr.w - tw) / 2, nr.y + nr.h / 2 + th / 2, lbl);
        }
      continue;
      }
    filteredRoot.push_back(node);
    }
  renderScreen.root = std::move(filteredRoot);

  ModUiRenderer::PaintContext ctx{
    p, scale, effSlotTex, &renderer, 0.f, nullptr, nullptr, nullptr, nullptr,
    {}, {}, {}, {}, {}, false, false, theme, reg, locale, &resolver, &hooks,
    pass == DrawPass::Back ? ModUiRenderer::DrawPass::Back : ModUiRenderer::DrawPass::Front
    };
  ModUiRenderer::paintScreen(ctx, renderScreen, 0, 0, w(), h());
  }

void InventoryMenu::drawItems(Painter &p, DrawPass pass,
                              const Page &inv, const PageLocal& sel, int x0, int y, int wcount, int hcount) {
  if(state==State::LockPicking)
    return;

  if(tex!=nullptr && pass==DrawPass::Back) {
    p.setBrush(*tex);
    p.drawRect(x0,y,slotSize().w*wcount,slotSize().h*hcount,
               0,0,tex->w(),tex->h());
    }

  auto   it = inv.iterator();
  size_t id = 0;
  for(size_t i=0; it.isValid() && i<sel.scroll*size_t(wcount); ++i) {
    ++it;
    ++id;
    }
  for(int i=0;i<hcount;++i) {
    for(int r=0;r<wcount;++r) {
      const int x = x0 + r*slotSize().w;
      if(pass==DrawPass::Back) {
        p.setBrush(*slot);
        p.drawRect(x,y,slotSize().w,slotSize().h,
                   0,0,slot->w(),slot->h());
        }
      if(it.isValid()) {
        drawSlot(p,pass, it,inv,sel, x,y, slotSize().w, slotSize().h, id, slot, selT);
        ++it;
        ++id;
        }
      }
    y += slotSize().h;
    }
  }

void InventoryMenu::drawSlot(Painter &p, DrawPass pass, const Inventory::Iterator &it,
                             const Page& page, const PageLocal &sel,
                             int x, int y, int cellW, int cellH, size_t id,
                             const Tempest::Texture2d* slotTex, const Tempest::Texture2d* selTex) {
  const Texture2d* effSlot = slotTex ? slotTex : slot;
  const Texture2d* effSel  = selTex  ? selTex  : selT;
  if(!effSlot)
    return;

  auto& active = activePage();
  const float scale = GameHost::inst().widgetInterfaceScale(this);

  if(pass==DrawPass::Back) {
    if((!it.isValid() && id==0) || (id==sel.sel && &page==&active)){
      if(effSel != nullptr) {
        p.setBrush(*effSel);
        p.drawRect(x,y,cellW,cellH, 0,0,effSel->w(),effSel->h());
        }
      }

    if(!it.isValid())
      return;

    if(it.isEquipped() && selU!=nullptr) {
      p.setBrush(*selU);
      p.drawRect(x,y,cellW,cellH,
                 0,0,selU->w(),selU->h());
      }

    const int dsz = (id==sel.sel ? 5 : 0);
    it->drawInventory(renderer,x-dsz,y-dsz,cellW+2*dsz,cellH+2*dsz);
    } else {
    if(!it.isValid())
      return;
    auto fnt = Resources::font(scale);

    if(it.count()>1) {
      string_frm vint(int(it.count()));
      auto sz = fnt.textSize(vint);
      fnt.drawText(p,x+cellW-sz.w-10,
                   y+cellH-10,
                   vint);
      }

    if(it.slot()!=Item::NSLOT) {
      fnt = Resources::font(Resources::FontType::Red, scale);

      string_frm vint(int(it.slot()));
      auto sz = fnt.textSize(vint);
      fnt.drawText(p,x+10,
                   y+cellH/2+sz.h/2,
                   vint);
      }
    }
  }

void InventoryMenu::drawGold(Painter &p, Npc &player, int x, int y) {
  if(!slot)
    return;
  auto           w    = GameHost::inst().activeWorld();
  auto           txt  = w ? w->rules().currencyName() : "";
  if(txt.empty())
    return;
  const size_t   gold = player.inventory().goldCount();

  string_frm vint(txt," : ",int(gold));
  drawHeader(p,vint,x,y);
  }

void InventoryMenu::drawHeader(Painter &p, std::string_view title, int x, int y) {
  const float scale = GameHost::inst().widgetInterfaceScale(this);
  auto&       fnt   = Resources::font(scale);

  const int   tw    = fnt.textSize(title).w;
  const int   th    = fnt.textSize(title).h;
  const int   padd  = int(8*scale);
  const int   dw    = std::max(slotSize().w*2, tw+padd*2);
  const int   dh    = int(34*scale);

  if(tex) {
    p.setBrush(*tex);
    p.drawRect(x,y,dw,dh, 0,0,tex->w(),tex->h());
    }
  if(slot) {
    p.setBrush(*slot);
    p.drawRect(x,y,dw,dh, 0,0,slot->w(),slot->h());
    }

  fnt.drawText(p,x+(dw-tw)/2,y+dh/2+th/2,title);
  }

void InventoryMenu::drawInfo(Painter &p) {
  const float scale = GameHost::inst().widgetInterfaceScale(this);
  const int   dw    = std::min(w(), int(720*scale));
  const int   dh    = infoHeight();
  const int   x     = (w()-dw)/2;
  const int   y     = h()-dh-20;
  drawInfoAt(p, x, y, dw, dh, tex, Resources::font(scale));
  }

void InventoryMenu::drawInfoAt(Painter &p, int x, int y, int dw, int dh,
                               const Texture2d* backTex, const GthFont& fnt) {
  auto& pg  = activePage();
  auto& sel = activePageSel();

  auto it = pg.get(sel.sel);
  if(!it.isValid())
    return;

  auto& r = *pg.get(sel.sel);
  if(backTex != nullptr) {
    p.setBrush(*backTex);
    p.drawRect(x,y,dw,dh,
               0,0,backTex->w(),backTex->h());
    }

  auto  desc = r.description();
  int   tw   = fnt.textSize(desc).w;

  fnt.drawText(p,x+(dw-tw)/2,y+int(fnt.pixelSize()),desc);

  bool rowUsed[Item::MAX_UI_ROWS] = {};
  for(size_t i=0;i<Item::MAX_UI_ROWS;++i){
    auto    txt = r.uiText(i);
    int32_t val = r.uiValue(i);

    if(i+1==Item::MAX_UI_ROWS && state==State::Trade && player!=nullptr && trader!=nullptr) {
      const bool selling = pg.is(&player->inventory());
      val = selling ? r.sellCost() : r.buyCost();
      if(auto* mh = player->world().modHost(); mh!=nullptr && mh->hasTradeQuoteHook()) {
        modkit::RealWorldAdapter adapter(player->world());
        val = mh->evaluateTradeQuote(adapter,
                                     selling ? trader->entityId() : player->entityId(),
                                     selling ? player->entityId() : trader->entityId(),
                                     r.uid(), val, !selling);
        }
      if(txt.empty() && val==0)
        continue;
      } else if(txt.empty()) {
      continue;
      }
    rowUsed[i] = true;

    string_frm vint(val);
    int tw = fnt.textSize(vint).w;

    if(!txt.empty())
      fnt.drawText(p, x+20,  y+int(i+2)*fnt.pixelSize(), txt);
    if(val!=0)
      fnt.drawText(p,x+dw-tw-20,y+int(i+2)*fnt.pixelSize(),vint);
    }

  std::vector<std::pair<std::string, std::string>> extraRows;
  if(const auto* props = r.props())
    extraRows = props->tooltipRows();
  if(player != nullptr) {
    if(auto* mh = player->world().modHost(); mh != nullptr && mh->hasTooltipHook()) {
      const Npc* ownerNpc = (trader != nullptr && !pg.is(&player->inventory())) ? trader : player;
      modkit::RealWorldAdapter adapter(player->world());
      const auto modRows = mh->evaluateItemTooltip(adapter, ownerNpc->entityId(), r.uid());
      for(const auto& mr : modRows)
        extraRows.emplace_back(mr.label, mr.value);
      }
    }
  if(!extraRows.empty()) {
    size_t extraIdx = 0;
    for(size_t i=0; i+1<Item::MAX_UI_ROWS && extraIdx<extraRows.size(); ++i) {
      if(rowUsed[i])
        continue;
      const auto& [label, valStr] = extraRows[extraIdx++];
      const int vtw = fnt.textSize(valStr).w;
      fnt.drawText(p, x+20, y+int(i+2)*fnt.pixelSize(), label);
      if(!valStr.empty())
        fnt.drawText(p, x+dw-vtw-20, y+int(i+2)*fnt.pixelSize(), valStr);
      }
    }

  const int sz = dh;
  r.drawInventory(renderer,x+dw-sz-sz/2,y,sz,sz);
  }

void InventoryMenu::draw(Tempest::Encoder<CommandBuffer>& cmd) {
  renderer.draw(cmd);
  }
