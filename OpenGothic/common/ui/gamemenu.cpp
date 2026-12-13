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

  Rect   initRect;
  Point  initInfoPos;
  SystemScreens::computeLayout(state, *this, owner.w(), owner.h(), initRect, initInfoPos);
  if(initRect.w > 0 && initRect.h > 0)
    resize(initRect.w, initRect.h);
  setPosition(initRect.x, initRect.y);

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
  Resources::device().waitIdle(); // safe-delete savethumb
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

void GameMenu::onMouseDown(MouseEvent& e) {
  if(SystemScreens::onMouseDown(state, owner, keyCodec, e.x - x(), e.y - y(), kClose,
                                [this](SystemScreens::Item& list) { execChronicle(list); }))
    update();
  }

void GameMenu::onTick() {
  Rect  sRect;
  Point unusedInfo;
  SystemScreens::computeLayout(state, *this, owner.w(), owner.h(), sRect, unusedInfo);
  if(sRect.w > 0 && sRect.h > 0)
    resize(sRect.w, sRect.h);
  setPosition(sRect.x, sRect.y);
  update();
  }

void GameMenu::processMusicTheme() {
  SystemScreens::processMusicTheme(state);
  }

void GameMenu::paintEvent(PaintEvent& e) {
  Painter p(e);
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
