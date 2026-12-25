#include "gamemenu.h"

#include <Tempest/Painter>

#include "game/gamehost.h"
#include "resources.h"
#include "settings.h"
#include "ui/menuroot.h"

using namespace Tempest;

GameMenu::GameMenu(MenuRoot& owner, KeyCodec& keyCodec, std::string_view menuSection, KeyCodec::Action kClose)
  : owner(owner), keyCodec(keyCodec), kClose(kClose) {
  setCursorShape(CursorShape::Hidden);
  timer.timeout.bind(this, &GameMenu::onTick);
  timer.start(100);

  state.textBuf.reserve(64);
  state.screenId = SystemScreens::canonicalId(menuSection);
  if(SystemScreens::findScreen(state.screenId) == nullptr)
    state.screenId = std::string(menuSection);

  SystemScreens::initItems(state);
  state.diary = (menuSection == "MENU_LOG" || state.screenId == "gothic:journal");
  if(state.diary)
    addChronicleItems();

  place();

  const auto* scr = SystemScreens::findScreen(state.screenId);
  const int defSel = (scr != nullptr)
      ? (GameHost::inst().isInGameAndAlive() ? scr->defaultIngame : scr->defaultOutgame)
      : 0;
  SystemScreens::setSelection(state, defSel);
  SystemScreens::updateValues(state);
  if(state.diary && benchDiary.chronicle)
    applyBenchDiary();

  GameHost::inst().pushPause();
  }

GameMenu::~GameMenu() {
  Settings::flush();
  GameHost::inst().popPause();
  Resources::waitIdle(); // safe-delete savethumb
  }

void GameMenu::reloadItems() {
  state.items.erase(
      std::remove_if(state.items.begin(), state.items.end(),
                     [](const SystemScreens::Item& it) { return isChronicleSlot(it); }),
      state.items.end());
  SystemScreens::reloadItems(state);
  if(state.diary)
    addChronicleItems();
  SystemScreens::updateValues(state);
  if(const auto* pl = GameHost::inst().activePlayer())
    SystemScreens::setPlayer(state, *pl);
  }

void GameMenu::setPlayer(const Npc& pl) {
  SystemScreens::setPlayer(state, pl);
  }

void GameMenu::onKeyboard(KeyCodec::Action k) {
  if(SystemScreens::onKeyboard(state, owner, keyCodec, k, kClose,
                               [this](SystemScreens::Item& list) { execChronicle(list); }))
    update();
  }

void GameMenu::select(size_t item) {
  SystemScreens::setSelection(state, int(item));
  if(auto* sel = SystemScreens::selectedItem(state))
    SystemScreens::updateSavThumb(state, *sel);
  }

bool GameMenu::onMouseDrag(const Point& pos) {
  if(!FrontMenu::supports(state))
    return false;
  if(dragged.bar) {
    FrontMenu::slide(state, dragged, pos.x - x());
    update();
    }
  return true;
  }

void GameMenu::mouseMoveEvent(MouseEvent& e) {
  if(!FrontMenu::supports(state)) {
    e.ignore();
    return;
    }
  // Taken here: the main window would put the mouse back into the middle of a full screen.
  static Point last = {-1, -1}; // the system repeats the last place when windows change under the mouse
  if(e.pos() == last)
    return;
  last = e.pos();
  const auto* hit = front.at(last);
  if(hit != nullptr && hit->item != state.curItem) {
    select(hit->item);
    update();
    }
  }

void GameMenu::onMouseUp() {
  dragged = {};
  }

void GameMenu::onMouseDown(MouseEvent& e) {
  if(FrontMenu::supports(state)) {
    const auto* at = front.at(e.pos() - Point(x(), y()));
    if(at == nullptr)
      return;
    const auto hit = *at;
    select(hit.item);
    if(state.curItem != hit.item) { // it cannot be chosen any more: never run the row the selection went on to
      update();
      return;
      }
    if(hit.bar) {
      dragged = hit;
      onMouseDrag(e.pos());
      return;
      }
    onKeyboard(hit.step == 0 ? KeyCodec::ActionGeneric : hit.step < 0 ? KeyCodec::Left : KeyCodec::Right);
    return;
    }
  if(SystemScreens::onMouseDown(state, owner, keyCodec, e.x - x(), e.y - y(), kClose,
                                [this](SystemScreens::Item& list) { execChronicle(list); }))
    update();
  }

void GameMenu::onTick() {
  place();
  update();
  }

void GameMenu::place() {
  const bool out = FrontMenu::supports(state);
  setCursorShape(out ? CursorShape::Arrow : CursorShape::Hidden);
  if(out) {
    resize(std::max(1, owner.w()), std::max(1, owner.h()));
    setPosition(0, 0);
    return;
    }
  Rect  sRect;
  Point unusedInfo;
  SystemScreens::computeLayout(state, *this, owner.w(), owner.h(), sRect, unusedInfo);
  if(sRect.w > 0 && sRect.h > 0)
    resize(sRect.w, sRect.h);
  setPosition(sRect.x, sRect.y);
  }

void GameMenu::processMusicTheme() {
  SystemScreens::processMusicTheme(state);
  }

void GameMenu::paintEvent(PaintEvent& e) {
  Painter p(e);
  if(FrontMenu::supports(state)) {
    front.paint(state, p, w(), h());
    return;
    }
  SystemScreens::paint(
      state, p, *this, owner, w(), h(),
      [this](Painter& cp, SystemScreens::Item& it, int x, int y, int cw, int ch) {
        drawChronicle(cp, it, x, y, cw, ch);
        },
      [this](Painter& cp) {
        drawChronicleFrame(cp);
        });
  }

void GameMenu::resizeEvent(SizeEvent&) {
  onTick();
  }
