#include "gamemenu.h"
#include "utils/utf8.h"
#include "gamemusic.h"

#include <Tempest/Painter>
#include <Tempest/Log>
#include <Tempest/TextCodec>
#include <Tempest/Dialog>

#include <algorithm>

#include "utils/string_frm.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "ui/menuroot.h"
#include "utils/gthfont.h"
#include "utils/fileutil.h"
#include "utils/keycodec.h"
#include "game/definitions/musicdefinitions.h"
#include "game/definitions/basescripts.h"
#include "game/definitions/nativebasecatalog.h"
#include "game/serialize.h"
#include "game/savegameheader.h"
#include "modkit/modcontent.h"
#include "modkit/modhost.h"
#include "commandline.h"
#include "gothic.h"
#include "settings.h"
#include "resources.h"
#include "build.h"

using namespace Tempest;

static const float scriptDiv=8192.0f;

struct GameMenu::ListContentDialog : Dialog {
  ListContentDialog(Item& textView):textView(textView) {
    setFocusPolicy(ClickFocus);
    setCursorShape(CursorShape::Hidden);
    setFocus(true);
    }

  void mouseDownEvent(MouseEvent& e) override {
    if(e.button==Event::ButtonRight) {
      close();
      }
    }

  void mouseWheelEvent(Tempest::MouseEvent& event) override {
    onMove(-event.delta);
    }

  void keyDownEvent(KeyEvent &e) override { e.accept(); }
  void keyUpEvent  (KeyEvent &e) override {
    if(e.key==Event::K_ESCAPE) {
      close();
      return;
      }
    if(e.key==Event::K_W || e.key==Event::K_Up) {
      onMove(-1);
      }
    if(e.key==Event::K_S || e.key==Event::K_Down) {
      onMove(+1);
      }
    }

  void onMove(int dy) {
    if(dy<0) {
      if(textView.scroll>0)
        textView.scroll--;
      }
    if(dy>0) {
      // will be clamped at draw
      textView.scroll++;
      }
    }

  void paintEvent (PaintEvent&) override {}
  void paintShadow(PaintEvent&) override {}

  Item& textView;
  };

struct GameMenu::ListViewDialog : Dialog {
  ListViewDialog(GameMenu& owner, Item& list):owner(owner),list(list){
    setFocusPolicy(ClickFocus);
    setCursorShape(CursorShape::Hidden);
    setFocus(true);
    status = toStatus(list.handle->user_string[0]);
    }

  void mouseDownEvent(MouseEvent& e) override {
    if(e.button==Event::ButtonLeft) {
      showQuest();
      }
    if(e.button==Event::ButtonRight) {
      close();
      }
    }

  void showQuest() {
    auto  prev = owner.curItem;
    auto* next = owner.selectedContentItem(&list);
    auto* ql   = selectedQuest();
    if(next==nullptr || ql==nullptr)
      return;

    auto vis = next->visible;
    next->visible = true;

    std::string text;
    for(size_t i=0; i<ql->entry.size(); ++i) {
      text += ql->entry[i];
      if(i+1<ql->entry.size())
        text+="\n---\n";
      }
    next->scroll          = 0;
    next->handle->text[0] = text;

    for(uint32_t i=0; i<MenuDefinitions::Menu::item_count; ++i)
      if(&owner.hItems[i]==next) {
        owner.curItem = i;
        break;
        }

    ListContentDialog dlg(*next);
    dlg.resize(owner.owner.size());
    dlg.exec();
    next->visible = vis;
    owner.curItem = prev;
    }

  void keyDownEvent(KeyEvent &e) override { e.accept(); }

  void keyRepeatEvent(KeyEvent &e) override {
    keyUpEvent(e);
    }

  void keyUpEvent  (KeyEvent &e) override {
    if(e.key==Event::K_Return) {
      showQuest();
      return;
      }
    if(e.key==Event::K_ESCAPE) {
      close();
      return;
      }
    if(e.key==Event::K_W || e.key==Event::K_Up) {
      onMove(-1);
      }
    if(e.key==Event::K_S || e.key==Event::K_Down) {
      onMove(+1);
      }
    }

  void mouseWheelEvent(Tempest::MouseEvent& event) override {
    onMove(-event.delta);
    }

  void onMove(int dy) {
    if(dy<0) {
      if(list.value>0)
        list.value--;
      }
    if(dy>0) {
      const size_t num = numQuests();
      if(list.value+1<int(num))
        list.value++;
      }
    update();
    }

  void paintEvent (PaintEvent&) override {}
  void paintShadow(PaintEvent&) override {}

  size_t numQuests() const {
    return size_t(GameMenu::numQuests(Gothic::inst().questLog(),status));
    }

  const QuestLog::Quest* selectedQuest() const {
    int32_t num = 0;
    if(auto ql=Gothic::inst().questLog()) {
      for(size_t i=0; i<ql->questCount(); ++i) {
        auto& quest = ql->quest(ql->questCount()-i-1);
        if(!isCompatible(quest,status))
          continue;
        if(num==list.value)
          return &quest;
        ++num;
        }
      }
    return nullptr;
    }

  GameMenu& owner;
  Item&     list;
  QuestStat status = QuestStat::Log;
  };

struct GameMenu::KeyEditDialog : Dialog {
  KeyEditDialog(){
    setFocusPolicy(ClickFocus);
    setCursorShape(CursorShape::Hidden);
    setFocus(true);
    }
  void keyDownEvent(KeyEvent &e) override { e.accept(); }
  void keyUpEvent  (KeyEvent &e) override {
    close();
    key = e.key;
    }

  void mouseDownEvent(MouseEvent& e) override { e.accept(); }
  void mouseUpEvent  (MouseEvent& e) override {
    close();
    mkey = e.button;
    }

  void paintEvent (PaintEvent&) override {}
  void paintShadow(PaintEvent&) override {}

  Event::KeyType     key  = Event::K_ESCAPE;
  Event::MouseButton mkey = Event::ButtonNone;
  };

struct GameMenu::SavNameDialog : Dialog {
  SavNameDialog(std::string& text):text(text), text0(text) {
    setFocusPolicy(ClickFocus);
    setCursorShape(CursorShape::Hidden);
    setFocus(true);
    }

  void mouseDownEvent(MouseEvent& e) override { e.accept(); }
  void mouseUpEvent  (MouseEvent&) override {
    close();
    accepted = true;
    }

  void keyDownEvent(KeyEvent &e) override { e.accept(); }
  void keyUpEvent  (KeyEvent &e) override {
    update();

    if(e.key==Event::K_ESCAPE) {
      text = text0;
      close();
      return;
      }
    if(e.key==Event::K_Return) {
      accepted = true;
      close();
      return;
      }
    if(e.key==Event::K_Back && text.size()>0) {
      text.resize(GothicText::prevGrapheme(text,text.size()));
      }
    }

  void textInputEvent(TextInputEvent& e) override {
    text.append(e.text);
    update();
    }

  void paintEvent (PaintEvent&) override {}
  void paintShadow(PaintEvent&) override {}

  std::string& text;
  std::string  text0;

  bool         accepted = false;
  };

struct GameMenu::ModMismatchDialog : Dialog {
  explicit ModMismatchDialog(const modkit::SaveModDiff& diff) : diff(diff) {
    setFocusPolicy(ClickFocus);
    setCursorShape(CursorShape::Arrow);
    setFocus(true);
    backTex = Resources::loadTexture("DLG_CHOICE.TGA");
    }

  int buttonAtPoint(int mx, int my) const {
    const float scale = Gothic::interfaceScale(this);
    const auto& fntNorm = Resources::font(Resources::FontType::Normal, scale);
    const int panelW = std::min(w() - int(40*scale), int(680*scale));
    const int panelH = std::min(h() - int(40*scale), int(400*scale));
    const int px     = (w() - panelW) / 2;
    const int py     = (h() - panelH) / 2;
    const int pad    = int(24*scale);
    const int lineH  = std::max(int(fntNorm.pixelSize()) + int(10*scale), int(26*scale));
    const int actH   = lineH + int(4*scale);
    const int actY   = py + panelH - pad - lineH - actH - int(8*scale);
    if(my < actY || my > actY + actH)
      return -1;
    const int gap  = int(14*scale);
    const int btnW = (panelW - pad*2 - gap) / 2;
    const int x0   = px + pad;
    const int x1   = x0 + btnW + gap;
    if(mx >= x0 && mx <= x0 + btnW)
      return 0;
    if(mx >= x1 && mx <= x1 + btnW)
      return 1;
    return -1;
    }

  void mouseDownEvent(MouseEvent& e) override {
    if(e.button == Event::ButtonRight) {
      confirmed = false;
      close();
      e.accept();
      return;
      }
    if(e.button == Event::ButtonLeft) {
      const int idx = buttonAtPoint(e.x, e.y);
      if(idx == 0) {
        confirmed = false;
        close();
        } else if(idx == 1) {
        confirmed = true;
        close();
        }
      }
    e.accept();
    }

  void mouseMoveEvent(MouseEvent& e) override {
    const int idx = buttonAtPoint(e.x, e.y);
    if(idx >= 0 && idx != choice) {
      choice = idx;
      update();
      }
    e.accept();
    }

  void keyDownEvent(KeyEvent& e) override { e.accept(); }
  void keyUpEvent(KeyEvent& e) override {
    if(e.key == Event::K_ESCAPE) {
      confirmed = false;
      close();
      return;
      }
    if(e.key == Event::K_Left || e.key == Event::K_A || e.key == Event::K_Up || e.key == Event::K_W) {
      choice = (choice == 0) ? 1 : 0;
      Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_BROWSE"));
      update();
      return;
      }
    if(e.key == Event::K_Right || e.key == Event::K_D || e.key == Event::K_Down || e.key == Event::K_S || e.key == Event::K_Tab) {
      choice = (choice == 0) ? 1 : 0;
      Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_BROWSE"));
      update();
      return;
      }
    if(e.key == Event::K_Return) {
      confirmed = (choice == 1);
      close();
      return;
      }
    }

  void paintShadow(PaintEvent& e) override {
    Painter p(e);
    p.setBrush(Brush(Color(0.f, 0.f, 0.f, 0.58f), Painter::Alpha));
    p.drawRect(0, 0, w(), h());
    }

  void paintEvent(PaintEvent& e) override {
    Painter p(e);
    const float scale   = Gothic::interfaceScale(this);
    const auto& fntNorm = Resources::font(Resources::FontType::Normal, scale);
    const auto& fntHi   = Resources::font(Resources::FontType::Hi,     scale);
    const auto& fntRed  = Resources::font(Resources::FontType::Red,    scale);

    const int panelW = std::min(w() - int(40*scale), int(680*scale));
    const int panelH = std::min(h() - int(40*scale), int(400*scale));
    const int px     = (w() - panelW) / 2;
    const int py     = (h() - panelH) / 2;
    const int pad    = int(24*scale);
    const int lineH  = std::max(int(fntNorm.pixelSize()) + int(10*scale), int(26*scale));
    const int ruleH  = std::max(1, int(scale));
    const Brush ruleBrush(Color(0.72f, 0.58f, 0.36f, 0.45f), Painter::Alpha);

    if(backTex != nullptr) {
      p.setBrush(Brush(Color(0.03f, 0.02f, 0.015f, 0.65f), Painter::Alpha));
      p.drawRect(px, py, panelW, panelH);
      p.setBrush(*backTex);
      p.drawRect(px, py, panelW, panelH, 0, 0, backTex->w(), backTex->h());
      } else {
      p.setBrush(Brush(Color(0.07f, 0.05f, 0.04f, 0.96f), Painter::Alpha));
      p.drawRect(px, py, panelW, panelH);
      }

    const std::string title = "Save Mod Mismatch";
    const int titleW = fntRed.textSize(title).w;
    int cy = py + pad + int(fntRed.pixelSize());
    fntRed.drawText(p, px + (panelW - titleW)/2, cy, title);

    const int headerRuleY = cy + int(10*scale);
    const int actH        = lineH + int(4*scale);
    const int actY        = py + panelH - pad - lineH - actH - int(8*scale);
    const int footerRuleY = actY - int(10*scale);

    p.setBrush(ruleBrush);
    p.drawRect(px + pad, headerRuleY, panelW - pad*2, ruleH);
    p.drawRect(px + pad, footerRuleY, panelW - pad*2, ruleH);

    cy = headerRuleY + int(12*scale) + int(fntNorm.pixelSize());
    const int bodyLimitY = footerRuleY - lineH - int(6*scale);
    constexpr size_t maxList = 5;

    if(!diff.missingMods.empty() && cy <= bodyLimitY) {
      fntRed.drawText(p, px + pad, cy, "Missing or disabled mods:");
      cy += lineH;
      const size_t shown = std::min(maxList, diff.missingMods.size());
      for(size_t i = 0; i < shown && cy <= bodyLimitY; ++i) {
        const auto& m = diff.missingMods[i];
        std::string line = "  - " + m.id;
        if(!m.version.empty())
          line += " (v" + m.version + ")";
        fntNorm.drawText(p, px + pad, cy, line);
        cy += lineH;
        }
      if(diff.missingMods.size() > shown && cy <= bodyLimitY) {
        fntNorm.drawText(p, px + pad, cy,
                         "  ... +" + std::to_string(diff.missingMods.size() - shown) + " more");
        cy += lineH;
        }
      }

    if(!diff.changedMods.empty() && cy <= bodyLimitY) {
      fntHi.drawText(p, px + pad, cy, "Changed mod versions:");
      cy += lineH;
      const size_t shown = std::min(maxList, diff.changedMods.size());
      for(size_t i = 0; i < shown && cy <= bodyLimitY; ++i) {
        const auto& c = diff.changedMods[i];
        std::string line = "  - " + c.id + ": v" + c.savedVersion + " -> v" + c.activeVersion;
        if(c.schemaDowngrade())
          line += " [schema downgrade]";
        (c.schemaDowngrade() ? fntRed : fntNorm).drawText(p, px + pad, cy, line);
        cy += lineH;
        }
      if(diff.changedMods.size() > shown && cy <= bodyLimitY) {
        fntNorm.drawText(p, px + pad, cy,
                         "  ... +" + std::to_string(diff.changedMods.size() - shown) + " more");
        cy += lineH;
        }
      }

    const std::string note = "Items, recipes or quests from missing mods may disappear.";
    fntNorm.drawText(p, px + pad, footerRuleY - int(8*scale), note);

    const int gap  = int(14*scale);
    const int btnW = (panelW - pad*2 - gap) / 2;
    const int textOff = (actH + int(fntNorm.pixelSize())) / 2 - int(2*scale);
    auto drawBtn = [&](int idx, int bx, std::string_view label, bool danger) {
      const bool sel = (choice == idx);
      if(sel) {
        p.setBrush(Brush(Color(danger ? 0.38f : 0.32f, danger ? 0.16f : 0.23f, 0.10f, 0.65f), Painter::Alpha));
        p.drawRect(bx, actY, btnW, actH);
        p.setBrush(Brush(Color(0.88f, danger ? 0.36f : 0.68f, danger ? 0.25f : 0.30f, 0.92f), Painter::Alpha));
        p.drawRect(bx, actY, std::max(2, int(3*scale)), actH);
        } else {
        p.setBrush(Brush(Color(0.14f, 0.11f, 0.08f, 0.45f), Painter::Alpha));
        p.drawRect(bx, actY, btnW, actH);
        }
      const auto& bf = sel ? (danger ? fntRed : fntHi) : fntNorm;
      const int lw = bf.textSize(label).w;
      bf.drawText(p, bx + (btnW - lw)/2, actY + textOff, label);
      };

    drawBtn(0, px + pad, "Cancel (Esc)", false);
    drawBtn(1, px + pad + btnW + gap, "Load Anyway", true);

    const std::string hint = "Arrows: Choose    Enter: Confirm    Esc: Cancel";
    const int hw = fntNorm.textSize(hint).w;
    fntNorm.drawText(p, px + (panelW - hw)/2, py + panelH - pad + int(2*scale), hint);
    }

  const modkit::SaveModDiff& diff;
  const Tempest::Texture2d*  backTex   = nullptr;
  int                        choice    = 0;
  bool                       confirmed = false;
  };

GameMenu::GameMenu(MenuRoot &owner, KeyCodec& keyCodec, std::string_view menuSection, KeyCodec::Action kClose)
  :owner(owner), keyCodec(keyCodec), kClose(kClose) {
  setCursorShape(CursorShape::Hidden);
  timer.timeout.bind(this,&GameMenu::onTick);
  timer.start(100);

  textBuf.reserve(64);

  menu = owner.menu(menuSection);

  back = Resources::loadTexture(menu->back_pic);

  initItems();
  diary = menuSection=="MENU_LOG";
  if(diary)
    addChronicleItems();
  float infoX = 1000.0f/scriptDiv;
  float infoY = 7500.0f/scriptDiv;

  if(const auto pos = owner.infoPosition()) {
    infoX = float(pos->first)/scriptDiv;
    infoY = float(pos->second)/scriptDiv;
    }
  setPosition(int(infoX*float(w())),int(infoY*float(h())));

  setSelection(Gothic::inst().isInGameAndAlive() ? menu->default_ingame : menu->default_outgame);
  updateValues();
  if(diary && benchDiary.chronicle)
    applyBenchDiary();
  slider = Resources::loadTexture("MENU_SLIDER_POS.TGA");

  up     = Resources::loadTexture("O.TGA");
  down   = Resources::loadTexture("U.TGA");

  Gothic::inst().pushPause();
  }

GameMenu::~GameMenu() {
  Settings::flush();
  Gothic::inst().popPause();
  Resources::device().waitIdle(); // safe-delete savethumb
  }

void GameMenu::reloadItems() {
  for(int i=0; i<MenuDefinitions::Menu::item_count; ++i){
    hItems[i].handle = nullptr;
    if(isChronicleSlot(hItems[i]))
      hItems[i] = Item();
    }
  initItems();
  if(diary)
    addChronicleItems();
  updateValues();
  }

GameMenu::QuestStat GameMenu::toStatus(std::string_view str) {
  if(str=="CURRENTMISSIONS")
    return QuestStat::Current;
  if(str=="OLDMISSIONS")
    return QuestStat::Old;
  if(str=="FAILEDMISSIONS")
    return QuestStat::Failed;
  if(str=="LOG")
    return QuestStat::Log;
  return QuestStat::Log;
  }

bool GameMenu::isCompatible(const QuestLog::Quest& q, QuestStat st) {
  if(q.section==QuestLog::Section::Note && st==QuestStat::Log)
    return true;
  return (uint8_t(q.status)==uint8_t(st) && q.section!=QuestLog::Section::Note);
  }

int32_t GameMenu::numQuests(const QuestLog* ql, QuestStat st) {
  if(ql==nullptr)
    return 0;
  int32_t num = 0;
  for(size_t i=0; i<ql->questCount(); ++i)
    if(isCompatible(ql->quest(i),st))
      ++num;
  return num;
  }

void GameMenu::initItems() {
  for(int i=0; i<MenuDefinitions::Menu::item_count; ++i){
    if(menu->items[i].empty())
      continue;

    hItems[i].name = menu->items[i];

    hItems[i].handle = owner.menuItem(hItems[i].name);

    hItems[i].img = Resources::loadTexture(hItems[i].handle->backpic);

    if(hItems[i].handle->type==MenuDefinitions::MenuItemType::LISTBOX) {
      hItems[i].visible = false;
      }
    updateItem(hItems[i]);
    }
  }

void GameMenu::paintEvent(PaintEvent &e) {
  const float scale = Gothic::interfaceScale(this);

  Painter p(e);
  p.setScissor(-x(),-y(),owner.w(),owner.h());

  if(back) {
    p.setBrush(*back);
    p.drawRect(0,0,w(),h(),
               0,0,back->w(),back->h());
    }

  if(diary)
    drawChronicleFrame(p);
  for(auto& hItem:hItems)
    drawItem(p,hItem);

  if(menu->flags & MenuDefinitions::MenuFlag::SHOW_INFO) {
    if(auto sel=selectedItem()) {
      auto& item = sel->handle;
      if(item->text->size()>0) {
        auto             fnt   = Resources::font(scale);
        std::string_view txt   = item->text[1];
        int              tw    = fnt.textSize(txt).w;

        fnt.drawText(p,(w()-tw)/2,h()-int(7*scale),txt);
        }
      }
    }

  if(auto sel = selectedItem()) {
    if(sel->handle->on_sel_action_s[0] == "SAVEGAME_LOAD" && sel->savModDiff.hasWarning()) {
      const auto& fntRed = Resources::font(Resources::FontType::Red, scale);
      const std::string warn = "Warning: " + sel->savModDiff.shortWarning();
      const int padX = int(14*scale);
      const int boxH = std::max(int(fntRed.pixelSize()) + int(12*scale), int(28*scale));
      const int boxW = std::min(w() - int(32*scale), fntRed.textSize(warn).w + padX*2);
      const int bx   = (w() - boxW) / 2;
      const int by   = h() - boxH - int(32*scale);
      p.setBrush(Brush(Color(0.08f, 0.04f, 0.03f, 0.88f), Painter::Alpha));
      p.drawRect(bx, by, boxW, boxH);
      p.setBrush(Brush(Color(0.88f, 0.34f, 0.24f, 0.90f), Painter::Alpha));
      p.drawRect(bx, by, std::max(2, int(3*scale)), boxH);
      fntRed.drawText(p, bx + padX, by + (boxH + int(fntRed.pixelSize()))/2 - int(2*scale), warn);
      }
    }

  if(owner.hasVersionLine()) {
    if(Gothic::inst().isInGame()) {
      if(auto* world = Gothic::inst().world()) {
        if(auto* mh = world->modHost(); mh != nullptr && mh->hasMods()) {
          const auto& fntHi = Resources::font(Resources::FontType::Hi, scale);
          const std::string hint = "Mods Hub: F11 / Alt+M";
          const int hw = fntHi.textSize(hint).w;
          const int padX = int(10 * scale);
          const int bh   = int(fntHi.pixelSize()) + int(10 * scale);
          const int bw   = hw + padX * 2;
          const int bx   = w() - bw - int(25 * scale);
          const int by   = h() - int(25 * scale) - int(Resources::font(scale).pixelSize()) - bh - int(8 * scale);
          p.setBrush(Brush(Color(0.08f, 0.06f, 0.04f, 0.80f), Painter::Alpha));
          p.drawRect(bx, by, bw, bh);
          p.setBrush(Brush(Color(0.86f, 0.66f, 0.28f, 0.90f), Painter::Alpha));
          p.drawRect(bx, by, std::max(2, int(3 * scale)), bh);
          fntHi.drawText(p, bx + padX, by + (bh + int(fntHi.pixelSize())) / 2 - int(1 * scale), hint);
          }
        }
      }
    auto&       fnt   = Resources::font(scale);
    fnt.drawText(p, w()-fnt.textSize(appBuild).w-int(25*scale), h()-int(25*scale), appBuild);
    }
  }

void GameMenu::drawItem(Painter& p, Item& hItem) {
  if(!hItem.visible || hItem.name.empty())
    return;
  if(isHidden(hItem.handle))
    return;

  auto& item  = hItem.handle;
  auto flags = item->flags;
  getText(hItem,textBuf);

  const int32_t dimx = (item->dim_x!=-1) ? item->dim_x : 8192;
  const int32_t dimy = (item->dim_y!=-1) ? item->dim_y : 750;

  const int   x     = int(float(w()*item->pos_x)/scriptDiv);
  const int   y     = int(float(h()*item->pos_y)/scriptDiv);
  int         szX   = int(float(w()*dimx       )/scriptDiv);
  int         szY   = int(float(h()*dimy       )/scriptDiv);

  if(hItem.img && !hItem.img->isEmpty()) {
    p.setBrush(*hItem.img);
    p.drawRect(x,y,szX,szY,
               0,0,hItem.img->w(),hItem.img->h());
    }

  auto fnt = getTextFont(hItem);
  int  tw  = szX;
  int  th  = szY;

  AlignFlag txtAlign=NoAlign;
  if(flags & MenuDefinitions::MenuItemFlag::CENTERED) {
    txtAlign = AlignHCenter | AlignVCenter;
    }

  //p.setBrush(Color(1,1,1,1));
  //p.drawRect(x,y,szX,szY);
  {
  int padd = 0;
  if((flags & MenuDefinitions::MenuItemFlag::MULTILINE) &&
     std::min(tw,th)>100*2+fnt.pixelSize()) {
    padd = 100; // TODO: find out exact padding formula
    }
  auto tRect   = Rect(x+padd,y+fnt.pixelSize()+padd,
                      tw-2*padd, th-2*padd);

  if(flags & MenuDefinitions::MenuItemFlag::MULTILINE) {
    int lineCnt     = fnt.lineCount(tRect.w,textBuf.data());
    int linesInView = tRect.h/fnt.pixelSize();

    hItem.scroll = std::min(hItem.scroll, std::max(lineCnt-linesInView,0));
    hItem.scroll = std::max(hItem.scroll, 0);
    if(lineCnt>linesInView+hItem.scroll) {
      p.setBrush(*down);
      p.drawRect(x+(tw-down->w())/2, y+th-padd,
                 down->w(), down->h());
      }
    if(hItem.scroll>0) {
      p.setBrush(*up);
      p.drawRect(x+(tw-up->w())/2, y+padd-up->h(),
                 up->w(), up->h());
      }
    } else {
    tRect.h = std::max(tRect.h, fnt.pixelSize());
    }

  fnt.drawText(p, tRect.x,tRect.y, tRect.w, tRect.h,
               textBuf.data(), txtAlign, hItem.scroll);
  }

  if(item->type==MenuDefinitions::MenuItemType::SLIDER && slider!=nullptr) {
    drawSlider(p,hItem,x,y,szX,szY);
    }
  else if(item->type==MenuDefinitions::MenuItemType::LISTBOX && isChronicle(hItem)) {
    const int px = int(float(w()*item->frame_sizex)/scriptDiv);
    const int py = int(float(h()*item->frame_sizey)/scriptDiv);
    drawChronicle(p, hItem, x+px,y+py, szX-2*px,szY-2*py);
    }
  else if(item->type==MenuDefinitions::MenuItemType::LISTBOX) {
    if(auto ql = Gothic::inst().questLog()) {
      const int px = int(float(w()*item->frame_sizex)/scriptDiv);
      const int py = int(float(h()*item->frame_sizey)/scriptDiv);

      auto st = toStatus(item->user_string[0]);
      drawQuestList(p, hItem, x+px,y+py, szX-2*px,szY-2*py, *ql,st);
      }
    }
  else if(item->type==MenuDefinitions::MenuItemType::INPUT) {
    string_frm textBuf;
    if(item->on_chg_set_option_section=="KEYS") {
      auto keys = Settings::getS(item->on_chg_set_option_section, item->on_chg_set_option);
      if(&hItem!=ctrlInput)
        textBuf = KeyCodec::keysStr(keys); else
        textBuf = "_";
      }
    else {
      auto str = string_frm(item->text[0]);
      if(str.empty() && &hItem!=ctrlInput && saveSlotId(hItem)!=size_t(-1))
        str = "---";
      if(&hItem!=ctrlInput)
        textBuf = std::string_view(str); else
        textBuf = string_frm(str,"_");
      }

    fnt.drawText(p,
                 x,y+fnt.pixelSize(),
                 szX, std::max(szY,fnt.pixelSize()),
                 textBuf,
                 txtAlign);
    }
  }

void GameMenu::drawSlider(Painter& p, Item& it, int x, int y, int sw, int sh) {
  float k = float(sh/2)/float(slider->h());
  int w = int(float(slider->w())*k);
  int h = int(float(slider->h())*k);
  p.setBrush(*slider);

  auto& sec = it.handle->on_chg_set_option_section;
  auto& opt = it.handle->on_chg_set_option;
  if(sec.empty() || opt.empty())
    return;

  float v  = Settings::getF(sec, opt);
  int   dx = int(float(sw-w)*std::max(0.f,std::min(v,1.f)));
  p.drawRect(x+dx,y+(sh-h)/2,w,h,
             0,0,p.brush().w(),p.brush().h());
  }

void GameMenu::drawQuestList(Painter& p, Item& it, int x, int y, int w, int h,
                             const QuestLog& log, QuestStat st) {
  int     itY       = y;
  int32_t listId    = -1;
  int32_t listLen   = numQuests(&log,st);
  int32_t listBegin = it.scroll;
  int32_t listEnd   = listLen;

  const float scale = Gothic::interfaceScale(this);
  for(size_t i=0; i<log.questCount(); i++) {
    auto& quest = log.quest(log.questCount()-i-1);
    if(!isCompatible(quest,st))
      continue;
    ++listId;
    if(listId<listBegin)
      continue;

    auto ft = Resources::FontType::Normal;
    if(listId==it.value && selectedItem()==&it)
      ft = Resources::FontType::Hi;

    auto& fnt = Resources::font(it.handle->fontname,ft,scale);
    auto sz  = fnt.textSize(w,quest.name);
    if(itY+sz.h>h+y) {
      listEnd = listId;
      break;
      }

    fnt.drawText(p,x,itY+int(fnt.pixelSize()),w,sz.h,quest.name,Tempest::AlignLeft);
    itY+=sz.h;
    }

  if(listBegin>it.value) {
    it.scroll = std::max(it.scroll-1,0);
    update();
    }
  if(listEnd<=it.value) {
    it.scroll = std::min(it.scroll+1,listLen);
    update();
    }

  if(listEnd<listLen && down!=nullptr) {
    p.setBrush(*down);
    p.drawRect(x+w-down->w(),y+h-down->h(),
               down->w(),down->h());
    }
  if(listBegin>0 && up!=nullptr) {
    p.setBrush(*up);
    p.drawRect(x+w-up->w(),y,
               up->w(),up->h());
    }
  }

void GameMenu::resizeEvent(SizeEvent &) {
  onTick();
  }

void GameMenu::onKeyboard(KeyCodec::Action key) {
  auto sel = selectedItem();
  if(sel!=nullptr && isHorSelectable(sel->handle)) {
    if(key==KeyCodec::Left)
      key = KeyCodec::Forward;
    else if(key==KeyCodec::Right)
      key = KeyCodec::Back;
    }

  if(key==KeyCodec::Forward || key==KeyCodec::Back) {
    Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_BROWSE"));
    const int dy = (key==KeyCodec::Forward) ? -1 : +1;
    setSelection(int(curItem)+dy, dy);
    if(auto s = selectedItem())
      updateSavThumb(*s);
    update();
    }

  if((key==KeyCodec::Left || key==KeyCodec::Right) && sel!=nullptr) {
    const int dx = (key==KeyCodec::Left) ? -1 : +1;
    exec(*sel,dx,key);
    }

  if(key==KeyCodec::ActionGeneric && sel!=nullptr) {
    Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_SELECT"));
    exec(*sel,0,key);
    }
  if(key==KeyCodec::K_Del && sel!=nullptr) {
    Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_SELECT"));
    exec(*sel,0,key);
    }
  }

void GameMenu::onTick() {
  update();

  const float scale = Gothic::interfaceScale(this);
  const float fx    = 640.0f * scale;
  const float fy    = 480.0f * scale;

  const float wx = float(owner.w());
  const float wy = float(owner.h());

  Size size = {0, 0};
  if(menu->flags & MenuDefinitions::MenuFlag::DONT_SCALE_DIMENSION) {
    size = {int(float(menu->dim_x)*fx/scriptDiv),int(float(menu->dim_y)*fy/scriptDiv)};
    } else {
    size = {int(float(menu->dim_x)*wx/scriptDiv),int(float(menu->dim_y)*wy/scriptDiv)};
    }
  resize(size);

  if(menu->flags & MenuDefinitions::MenuFlag::ALIGN_CENTER) {
    setPosition((owner.w()-w())/2, (owner.h()-h())/2);
    } else {
    setPosition(int(float(menu->pos_x)/scriptDiv*fx), int(float(menu->pos_y)/scriptDiv*fy));
    }
  }

void GameMenu::processMusicTheme() {
  if(auto theme = Gothic::musicDef()[menu->music_theme])
    GameMusic::inst().setMusic(*theme,GameMusic::mkTags(GameMusic::Std,GameMusic::Day));
  }

GameMenu::Item *GameMenu::selectedItem() {
  if(curItem<MenuDefinitions::Menu::item_count)
    return &hItems[curItem];
  return nullptr;
  }

GameMenu::Item* GameMenu::selectedNextItem(Item *it) {
  uint32_t cur=curItem+1;
  for(uint32_t i=0;i<MenuDefinitions::Menu::item_count;++i)
    if(&hItems[i]==it) {
      cur=i+1;
      break;
      }

  for(int i=0;i<MenuDefinitions::Menu::item_count;++i,cur++) {
    cur%=MenuDefinitions::Menu::item_count;

    auto& it=hItems[cur].handle;
    if(isEnabled(it))
      return &hItems[cur];
    }
  return nullptr;
  }

GameMenu::Item* GameMenu::selectedContentItem(Item *it) {
  uint32_t cur=curItem+1;
  for(uint32_t i=0;i<MenuDefinitions::Menu::item_count;++i)
    if(&hItems[i]==it) {
      cur=i+1;
      break;
      }

  for(int i=0;i<MenuDefinitions::Menu::item_count;++i,cur++) {
    cur%=MenuDefinitions::Menu::item_count;

    auto& it=hItems[cur].handle;
    if(isEnabled(it) && it->type==MenuDefinitions::MenuItemType::TEXT)
      return &hItems[cur];
    }
  return nullptr;
  }

void GameMenu::setSelection(int desired, int seek) {
  uint32_t cur=uint32_t(desired);
  for(int i=0; i<MenuDefinitions::Menu::item_count; ++i,cur+=uint32_t(seek)) {
    cur%=MenuDefinitions::Menu::item_count;

    auto& it=hItems[cur].handle;
    if(isSelectable(it) && isEnabled(it)){
      curItem=cur;
      for(size_t i=0;i<MenuDefinitions::MenuItem::select_action_count;++i)
        if(it->on_sel_action[i]==int(MenuDefinitions::MenuItemSelectAction::EXECUTE_COMMANDS))
          execCommands(it->on_sel_action_s[i],false,KeyCodec::Idle);
      return;
      }
    }
  curItem=uint32_t(-1);
  }

void GameMenu::getText(const Item& it, std::vector<char> &out) {
  if(out.size()==0)
    out.resize(1);
  out[0]='\0';

  const auto& src = it.handle->text[0];
  if(it.handle->type==MenuDefinitions::MenuItemType::TEXT) {
    size_t size = src.size();
    out.resize(size+1);
    std::memcpy(out.data(),src.c_str(),size+1);
    return;
    }

  if(it.handle->type==MenuDefinitions::MenuItemType::CHOICEBOX) {
    strEnum(src,it.value,out);
    return;
    }
  }

const GthFont& GameMenu::getTextFont(const GameMenu::Item &it) {
  const float scale = Gothic::interfaceScale(this);
  GthFont ret;
  if(!isEnabled(it.handle))
    return Resources::font(it.handle->fontname, Resources::FontType::Disabled, scale);
  if(&it==selectedItem())
    return Resources::font(it.handle->fontname, Resources::FontType::Hi, scale);
  return Resources::font(it.handle->fontname, Resources::FontType::Normal, scale);
  }

bool GameMenu::isSelectable(const std::shared_ptr<MenuDefinitions::MenuItem>& item) {
  return item != nullptr && (item->flags & MenuDefinitions::MenuItemFlag::SELECTABLE) && !isHidden(item);
  }

bool GameMenu::isHorSelectable(const std::shared_ptr<MenuDefinitions::MenuItem>& item) {
  return item != nullptr && (item->flags & MenuDefinitions::MenuItemFlag::HOR_SELECTABLE) && !isHidden(item);
  }

bool GameMenu::isEnabled(const std::shared_ptr<MenuDefinitions::MenuItem>& item) {
  if(item==nullptr)
    return false;
  if((item->flags & MenuDefinitions::MenuItemFlag::ONLY_INGAME) && !Gothic::inst().isInGameAndAlive())
    return false;
  if((item->flags & MenuDefinitions::MenuItemFlag::ONLY_OUTGAME) && Gothic::inst().isInGameAndAlive())
    return false;
  return true;
  }

bool GameMenu::isHidden(const std::shared_ptr<MenuDefinitions::MenuItem>& item) {
  if(item==nullptr)
    return false;
  if(item->hide_if_option_set.empty())
    return false;

  auto opt = Settings::getI(item->hide_if_option_section_set,
                                         item->hide_if_option_set);
  return opt==item->hide_on_value;
  }

void GameMenu::exec(Item &p, int slideDx, KeyCodec::Action hint) {
  auto* it = &p;
  while(it!=nullptr) {
    if(it==&p)
      execSingle(*it,slideDx,hint); else
      execChgOption(*it,slideDx);
    if(it->handle->flags & MenuDefinitions::MenuItemFlag::EFFECTS) {
      auto next=selectedNextItem(it);
      if(next!=&p)
        it=next;
      } else {
      it=nullptr;
      }
    }

  if(closeFlag)
    owner.closeAll();
  else if(exitFlag)
    owner.popMenu();
  }

void GameMenu::execSingle(Item &it, int slideDx, KeyCodec::Action hint) {
  auto& item          = it.handle;
  auto& onSelAction   = item->on_sel_action;
  auto& onSelAction_S = item->on_sel_action_s;
  auto& onEventAction = item->on_event_action;

  if(item->type==MenuDefinitions::MenuItemType::INPUT && slideDx==0) {
    ctrlInput = &it;
    if(item->on_chg_set_option.empty()) {
      SavNameDialog dlg{item->text[0]};
      if(!it.savHdr.isCompatible())
        dlg.text = "";
      dlg.resize(owner.size());
      dlg.exec();
      ctrlInput = nullptr;
      if(!dlg.accepted)
        return;
      }
    else if(hint==KeyCodec::K_Del) {
      keyCodec.clear(item->on_chg_set_option_section, item->on_chg_set_option);
      updateItem(it);
      ctrlInput = nullptr;
      return; //HACK: there is a SEL_ACTION_BACK token in same item
      }
    else {
      KeyEditDialog dlg;
      dlg.resize(owner.size());
      dlg.exec();
      ctrlInput = nullptr;

      if(dlg.key==Event::K_ESCAPE && dlg.mkey==Event::ButtonNone)
        return;
      int32_t next = 0;
      if(dlg.key==Event::K_ESCAPE)
        next = KeyCodec::keyToCode(dlg.mkey); else
        next = KeyCodec::keyToCode(dlg.key);
      keyCodec.set(item->on_chg_set_option_section, item->on_chg_set_option, next);
      updateItem(it);
      return; //HACK: there is a SEL_ACTION_BACK token in same item
      }
    }

  for(size_t i=0; i<MenuDefinitions::MenuItem::select_action_count; ++i) {
    auto action = MenuDefinitions::MenuItemSelectAction(onSelAction[i]);
    switch(action) {
      case MenuDefinitions::MenuItemSelectAction::UNKNOWN:
        break;
      case MenuDefinitions::MenuItemSelectAction::BACK:
        Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_ESC"));
        exitFlag = true;
        break;
      case MenuDefinitions::MenuItemSelectAction::START_MENU:
        if(owner.hasMenu(onSelAction_S[i]))
          owner.pushMenu(new GameMenu(owner,keyCodec,onSelAction_S[i],keyClose()));
        break;
      case MenuDefinitions::MenuItemSelectAction::START_ITEM:
        break;
      case MenuDefinitions::MenuItemSelectAction::CLOSE:
        Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_ESC"));

        if(onSelAction_S[i]=="NEW_GAME") {
          Gothic::inst().onStartGame(Gothic::inst().defaultWorld());
          }
        else if(onSelAction_S[i]=="LEAVE_GAME") {
          Log::i("Exiting, by item action (`LEAVE_GAME`)");
          Tempest::SystemApi::exit();
          }
        else if(onSelAction_S[i]=="SAVEGAME_SAVE") {
          execSaveGame(it);
          }
        else if(onSelAction_S[i]=="SAVEGAME_LOAD"){
          if (!execLoadGame(it)){
            break;
          }
        }
        closeFlag = true;
        break;
      case MenuDefinitions::MenuItemSelectAction::CON_COMMANDS:
        // TODO: inline marvin commands
        break;
      case MenuDefinitions::MenuItemSelectAction::PLAY_SOUND:
        Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx(onSelAction_S[i]));
        break;
      case MenuDefinitions::MenuItemSelectAction::EXECUTE_COMMANDS:
        execCommands(onSelAction_S[i],true,hint);
        break;
      }
    }

  owner.execute(onEventAction[int(MenuDefinitions::MenuItemSelectEvent::EXECUTE)]);

  execChgOption(it,slideDx);
  }

void GameMenu::execChgOption(Item &item, int slideDx) {
  auto& sec = item.handle->on_chg_set_option_section;
  auto& opt = item.handle->on_chg_set_option;
  if(sec.empty() || opt.empty())
    return;

  if(item.handle->type==MenuDefinitions::MenuItemType::SLIDER && slideDx!=0) {
    updateItem(item);
    float v = Settings::getF(sec, opt);
    v  = std::max(0.f,std::min(v+float(slideDx)*0.03f,1.f));
    Settings::setF(sec, opt, v);
    }
  if(item.handle->type==MenuDefinitions::MenuItemType::CHOICEBOX) {
    updateItem(item);
    const int cnt = int(strEnumSize(item.handle->text[0]));
    if(slideDx==0 && cnt==2)
      slideDx = 1; // QoL: on/off toggle

    item.value += slideDx; // next value
    if(cnt>0)
      item.value = std::clamp(item.value,0,cnt-1);  else
      item.value = 0;
    Settings::setI(sec, opt, item.value);
    }
  }

void GameMenu::execSaveGame(const GameMenu::Item& item) {
  const size_t id = saveSlotId(item);
  if(id==size_t(-1))
    return;

  string_frm fname("save_slot_",int(id),".sav");
  Gothic::inst().save(fname,item.handle->text[0]);
  }

bool GameMenu::execLoadGame(const GameMenu::Item &item) {
  const size_t id = saveSlotId(item);
  if(id==size_t(-1) || !item.savHdr.isCompatible())
    return false;

  string_frm fname("save_slot_",int(id),".sav");
  if(!FileUtil::exists(TextCodec::toUtf16(fname.c_str())))
    return false;
  if(item.savModDiff.hasWarning()) {
    ModMismatchDialog dlg(item.savModDiff);
    dlg.resize(owner.size());
    dlg.exec();
    if(!dlg.confirmed)
      return false;
    }
  Gothic::inst().load(fname);
  return true;
  }

void GameMenu::execCommands(std::string str, bool isClick, KeyCodec::Action hint) {
  if(str.find("EFFECTS ")==0) {
    // menu log
    const char* arg0 = str.data()+std::strlen("EFFECTS ");
    for(uint32_t id=0; id<MenuDefinitions::Menu::item_count; ++id) {
      auto& i = hItems[id];
      if(i.handle != nullptr && i.handle->type==MenuDefinitions::MenuItemType::LISTBOX) {
        i.visible = (i.name==arg0);
        if(i.visible && isClick && isChronicle(i)) {
          execChronicle(i);
          }
        else if(i.visible && isClick) {
          const uint32_t prev = curItem;
          curItem = id;
          ListViewDialog dlg(*this,i);
          if(dlg.numQuests()==0) {
            curItem = prev;
            return;
            }
          dlg.resize(owner.size());
          dlg.exec();
          curItem = prev;
          }
        }
      }
    }

  if(!isClick)
    return;
  if(str.find("RUN ")==0) {
    const char* what = str.data()+4;
    while(*what==' ')
      ++what;
    for(auto& i:hItems)
      if(i.name==what)
        execSingle(i,0,hint);
    }
  if(str=="SETDEFAULT") {
    setDefaultKeys("KEYSDEFAULT0");
    }
  if(str=="SETALTERNATIVE") {
    setDefaultKeys("KEYSDEFAULT1");
    }
  }

void GameMenu::updateItem(GameMenu::Item &item) {
  auto& it   = item.handle;
  item.value = Settings::getI(it->on_chg_set_option_section, it->on_chg_set_option);
  updateSavTitle(item);
  }

void GameMenu::updateSavTitle(GameMenu::Item& sel) {
  if(sel.handle->on_sel_action_s[0]!="SAVEGAME_LOAD" &&
     sel.handle->on_sel_action_s[1]!="SAVEGAME_SAVE")
    return;
  const size_t id = saveSlotId(sel);
  if(id==size_t(-1))
    return;

  char fname[64]={};
  std::snprintf(fname,sizeof(fname)-1,"save_slot_%d.sav",int(id));

  sel.savHdr = {};
  sel.savPriview = {};
  sel.savModDiff = {};
  if(!FileUtil::exists(TextCodec::toUtf16(fname))) {
    sel.handle->text[0] = "---";
    return;
    }

  SaveGameHeader hdr;
  try {
    RFile     fin(fname);
    Serialize reader(fin);
    hdr=SaveGameHeader::load(reader,Gothic::inst().isStandaloneGame() ? nullptr : &baseStockProfile());
    if(!hdr.isCompatible()) {
      sel.handle->text[0] = hdr.incompatibility();
      return;
      }
    if(id!=0 || sel.handle->text[0].empty())
      sel.handle->text[0] = hdr.name;
    sel.savHdr = std::move(hdr);

    if(reader.setEntry("preview.jpg"))
      reader.read(sel.savPriview);

    if(sel.savHdr.version >= 58 && reader.setEntry("mods/manifest.json")) {
      std::string manifestJson;
      try {
        reader.read(manifestJson);
        }
      catch(...) {
        manifestJson.clear();
        }
      std::vector<modkit::SavedModEntry> savedMods;
      std::string parseErr;
      if(!manifestJson.empty() && modkit::parseSavedModsJson(manifestJson, savedMods, parseErr)) {
        std::vector<modkit::ModManifest> activeMods;
        if(auto* w = Gothic::inst().world(); w != nullptr && w->modHost() != nullptr) {
          activeMods = w->modHost()->manifests();
          } else {
          const auto cliMods = CommandLine::hasInstance() ? CommandLine::inst().modsDir() : std::string_view{};
          activeMods = modkit::activeModManifests(cliMods);
          }
        auto stripRootGame = [](auto& list) {
          list.erase(std::remove_if(list.begin(), list.end(), [](const auto& m) {
            return m.id == "gothic" || m.id == "base_gothic";
            }), list.end());
          };
        stripRootGame(savedMods);
        stripRootGame(activeMods);
        sel.savModDiff = modkit::compareSaveMods(savedMods, activeMods);
        }
      }
    }
  catch(std::bad_alloc&) {
    return;
    }
  catch(std::system_error& e) {
    Log::d(e.what());
    return;
    }
  catch(std::runtime_error&) {
    return;
    }
  }

void GameMenu::updateSavThumb(GameMenu::Item &sel) {
  if(sel.handle->on_sel_action_s[0]!="SAVEGAME_LOAD" &&
     sel.handle->on_sel_action_s[1]!="SAVEGAME_SAVE")
    return;

  if(!implUpdateSavThumb(sel)) {
    set("MENUITEM_LOADSAVE_THUMBPIC",static_cast<Texture2d*>(nullptr));
    set("MENUITEM_LOADSAVE_LEVELNAME_VALUE","");
    set("MENUITEM_LOADSAVE_DATETIME_VALUE", "");
    set("MENUITEM_LOADSAVE_GAMETIME_VALUE", "");
    set("MENUITEM_LOADSAVE_PLAYTIME_VALUE", "");
    }
  }

void GameMenu::updateVideo() {
  set("MENUITEM_VID_DEVICE_CHOICE",     Resources::renderer());
  set("MENUITEM_VID_RESOLUTION_CHOICE", "full|upscale(75%)|upscale(half)");
  }

void GameMenu::setDefaultKeys(std::string_view preset) {
  keyCodec.setDefaultKeys(preset);
  }

bool GameMenu::implUpdateSavThumb(GameMenu::Item& sel) {
  if(!sel.savHdr.isCompatible())
    return false;

  const SaveGameHeader& hdr = sel.savHdr;
  char form[64]={};
  Resources::device().waitIdle();
  savThumb = Resources::loadTexturePm(sel.savPriview);

  set("MENUITEM_LOADSAVE_THUMBPIC",       &savThumb);
  set("MENUITEM_LOADSAVE_LEVELNAME_VALUE",hdr.world);

  std::snprintf(form,sizeof(form),"%d.%d.%d - %d:%02d",int(hdr.pcTime.tm_mday),int(hdr.pcTime.tm_mon+1),int(1900+hdr.pcTime.tm_year), int(hdr.pcTime.tm_hour),int(hdr.pcTime.tm_min));
  set("MENUITEM_LOADSAVE_DATETIME_VALUE", form);

  std::snprintf(form,sizeof(form),"%d - %d:%02d",int(hdr.wrldTime.day()),int(hdr.wrldTime.hour()),int(hdr.wrldTime.minute()));
  set("MENUITEM_LOADSAVE_GAMETIME_VALUE", form);

  auto mins = hdr.playTime/(60*1000);
  std::snprintf(form,sizeof(form),"%dh %dmin",int(mins/60),int(mins%60));
  set("MENUITEM_LOADSAVE_PLAYTIME_VALUE", form);
  return true;
  }

size_t GameMenu::saveSlotId(const GameMenu::Item &sel) {
  const char* prefix[2] = {"MENUITEM_LOAD_SLOT", "MENUITEM_SAVE_SLOT"};
  for(auto p:prefix) {
    if(sel.name.find(p)==0){
      size_t off=std::strlen(p);
      size_t id=0;
      for(size_t i=off;i<sel.name.size();++i){
        if('0'<=sel.name[i] && sel.name[i]<='9') {
          id=id*10+size_t(sel.name[i]-'0');
          } else {
          return size_t(-1);
          }
        }
      return id;
      }
    }
  return size_t(-1);
  }

std::string_view GameMenu::strEnum(std::string_view en, int id, std::vector<char> &out) {
  int num=0;

  size_t i=0;
  for(size_t r=0; r<en.size(); ++r)
    if(en[r]=='#'){
      i=r+1;
      break;
      }

  for(;i<en.size();++i){
    size_t b=i;
    for(size_t r=i; r<en.size(); ++r,++i)
      if(en[r]=='|')
        break;

    if(id==num) {
      size_t sz=i-b;
      out.resize(sz+1);
      std::memcpy(&out[0],&en[b],sz);
      out[sz]='\0';
      return out.data();
      }
    ++num;
    }

  for(size_t i=0; i<en.size(); ++i){
    if(en[i]=='#' || en[i]=='|'){
      out.resize(i+1);
      std::memcpy(&out[0],en.data(),i);
      out[i]='\0';
      return out.data();
      }
    }

  return "";
  }

size_t GameMenu::strEnumSize(std::string_view en) {
  if(en.empty())
    return 0;
  size_t cnt = 0;
  for(size_t i=0; i<en.size(); ++i) {
    if(en[i]=='#' || en[i]=='|') {
      cnt += en[i]=='|' ? 2 : 1;
      i++;
      for(;i<en.size();++i) {
        if(en[i]=='|')
          cnt++;
        }
      }
    }
  return cnt;
  }

void GameMenu::set(std::string_view item, const Texture2d *value) {
  for(auto& i:hItems)
    if(i.name==item) {
      i.img = value;
      return;
      }
  }

void GameMenu::set(std::string_view item, const uint32_t value) {
  set(item,string_frm(value));
  }

void GameMenu::set(std::string_view item, const int32_t value) {
  set(item,string_frm(value));
  }

void GameMenu::set(std::string_view item, const int32_t value, const int32_t max) {
  set(item,string_frm(value,"/",max));
  }

void GameMenu::set(std::string_view item, std::string_view value) {
  for(auto& i:hItems)
    if(i.name==item) {
      i.handle->text[0] = value;
      return;
      }
  }

void GameMenu::updateValues() {
  gtime time;
  if(auto w = Gothic::inst().world())
    time = w->time();

  set("MENU_ITEM_PLAYERGUILD","Debugger");
  set("MENU_ITEM_LEVEL","0");
  set("MENUITEM_AUDIO_PROVIDER_CHOICE", "OpenGothic|GothicKit (Experimental)");
  for(auto& i:hItems) {
    if(i.name=="MENU_ITEM_CONTENT_VIEWER") {
      i.visible=false;
      }
    if(i.name=="MENU_ITEM_DAY") {
      i.handle->text[0] = std::to_string(time.day());
      }
    if(i.name=="MENU_ITEM_TIME") {
      char form[64]={};
      std::snprintf(form,sizeof(form),"%d:%02d",int(time.hour()),int(time.minute()));
      i.handle->text[0] = form;
      }
    }

  if(auto s = selectedItem())
    updateSavThumb(*s);

  updateVideo();
  }

void GameMenu::setPlayer(const Npc &pl) {
  const auto* catalog=baseNativeCatalog();
  if(catalog==nullptr || Gothic::inst().world()==nullptr)
    return;

  const auto strings=[&](std::string_view name) {
    const auto* constant=NativeBaseCatalog::findConstant(*catalog,name);
    return constant ? std::get_if<std::vector<std::string>>(&constant->values) : nullptr;
    };
  const auto* guilds=strings("TXT_GUILDS");
  const auto* talents=strings("TXT_TALENTS");
  const auto* skills=strings("TXT_TALENTS_SKILLS");
  const auto guild=size_t(pl.guild());
  if(guilds==nullptr || talents==nullptr || skills==nullptr || guild>=guilds->size() ||
     talents->size()<TALENT_MAX_G2 || skills->size()<TALENT_MAX_G2)
    return;

  set("MENU_ITEM_PLAYERGUILD",(*guilds)[guild]);

  set("MENU_ITEM_LEVEL",       pl.level());
  set("MENU_ITEM_EXP",         pl.experience());
  set("MENU_ITEM_LEVEL_NEXT",  pl.experienceNext());
  set("MENU_ITEM_LEARN",       pl.learningPoints());

  set("MENU_ITEM_ATTRIBUTE_1", pl.attribute(ATR_STRENGTH));
  set("MENU_ITEM_ATTRIBUTE_2", pl.attribute(ATR_DEXTERITY));
  set("MENU_ITEM_ATTRIBUTE_3", pl.attribute(ATR_MANA),      pl.attribute(ATR_MANAMAX));
  set("MENU_ITEM_ATTRIBUTE_4", pl.attribute(ATR_HITPOINTS), pl.attribute(ATR_HITPOINTSMAX));

  set("MENU_ITEM_ARMOR_11",    pl.protection(PROT_EDGE));
  set("MENU_ITEM_ARMOR_1",     pl.protection(PROT_BLUNT));
  set("MENU_ITEM_ARMOR_2",     pl.protection(PROT_POINT)); // not sure about it
  set("MENU_ITEM_ARMOR_3",     pl.protection(PROT_FIRE));
  set("MENU_ITEM_ARMOR_4",     pl.protection(PROT_MAGIC));

  const int  talentMax = TALENT_MAX_G2;
  for(uint16_t i=0; i<talentMax; ++i) {
    const auto& str=(*talents)[i];
    if(str.empty())
      continue;

    const int sk  = pl.talentSkill(Talent(i));
    const int val = pl.hitChance(Talent(i));

    set(string_frm("MENU_ITEM_TALENT_",i,"_TITLE"), str);
    set(string_frm("MENU_ITEM_TALENT_",i,"_SKILL"), strEnum((*skills)[i],sk,textBuf));
    set(string_frm("MENU_ITEM_TALENT_",i),          string_frm(val,"%"));
    }
  }
