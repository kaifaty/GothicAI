#include "menuroot.h"

#include <Tempest/Log>

#include "game/gamehost.h"
#include "resources.h"
#include "settings.h"
#include "ui/gamemenu.h"
#include "ui/systemscreens.h"

using namespace Tempest;

MenuRoot::MenuRoot(KeyCodec& keyCodec)
  : keyCodec(keyCodec) {
  setCursorShape(CursorShape::Hidden);

  menuLanguage = Settings::exists() ? Settings::getI("GAME", "language") : 0;
  Settings::inst().onSettingsChanged.bind(this, &MenuRoot::initSettings);
  }

MenuRoot::~MenuRoot() {
  Settings::inst().onSettingsChanged.ubind(this, &MenuRoot::initSettings);
  }

void MenuRoot::initSettings() {
  const int32_t lang = Settings::exists() ? Settings::getI("GAME", "language") : 0;
  if(lang == menuLanguage)
    return;
  menuLanguage = lang;

  for(auto& i : menuStack)
    i->reloadItems();
  if(current != nullptr)
    current->reloadItems();

  update();
  }

bool MenuRoot::hasMenu(std::string_view name) const {
  return SystemScreens::hasScreen(name);
  }

void MenuRoot::setMainMenu() {
  setMenu(GameHost::inst().menuMainName());
  showVersion(true);
  }

void MenuRoot::setMenu(std::string_view menuEv, KeyCodec::Action key) {
  if(!hasMenu(menuEv)) {
    Log::e("invalid menu-id: ", menuEv);
    return;
    }
  setMenu(new GameMenu(*this, keyCodec, menuEv, key));
  }

void MenuRoot::setMenu(GameMenu* w) {
  removeAllWidgets();
  if(w) {
    addWidget(w);
    w->onTick();
    w->update();
    }
  current = w;
  update();
  }

void MenuRoot::pushMenu(GameMenu* w) {
  if(widgetsCount() > 0) {
    takeWidget(current);
    menuStack.emplace_back(current);
    }
  if(w) {
    addWidget(w);
    w->onTick();
    w->update();
    }
  current = w;
  update();
  }

void MenuRoot::popMenu() {
  if(menuStack.empty()) {
    if(GameHost::inst().isInGame() || GameHost::inst().loadState() != GameHost::LoadState::Idle) {
      current = nullptr;
      removeAllWidgets();
      owner()->setFocus(true);
      update();
      }
    return;
    }
  GameMenu* w = menuStack.back().release();

  removeAllWidgets();
  addWidget(w);
  current = w;
  current->onTick();
  current->update();

  menuStack.pop_back();
  update();
  }

void MenuRoot::closeAll() {
  menuStack.clear();
  if(GameHost::inst().isInGame() || GameHost::inst().loadState() != GameHost::LoadState::Idle) {
    current = nullptr;
    removeAllWidgets();
    }
  }

bool MenuRoot::isActive() const {
  return current != nullptr;
  }

void MenuRoot::setPlayer(const Npc& pl) {
  if(current != nullptr)
    current->setPlayer(pl);
  }

void MenuRoot::processMusicTheme() {
  if(current != nullptr)
    current->processMusicTheme();
  }

void MenuRoot::showVersion(bool s) {
  showVersionHint = s;
  update();
  }

bool MenuRoot::hasVersionLine() const {
  return showVersionHint;
  }

void MenuRoot::redraw() {
  if(current != nullptr)
    current->update();
  }

void MenuRoot::resizeEvent(Tempest::SizeEvent&) {
  if(current != nullptr) {
    current->onTick();
    current->update();
    }
  for(auto& i : menuStack) {
    if(i != nullptr)
      i->onTick();
    }
  update();
  }

void MenuRoot::mouseDownEvent(MouseEvent& event) {
  if(current != nullptr) {
    if(event.button == Event::ButtonRight) {
      popMenu();
      } else {
      current->onMouseDown(event);
      }
    } else {
    event.ignore();
    }
  }

void MenuRoot::mouseUpEvent(MouseEvent&) {
  if(current != nullptr)
    current->onMouseUp();
  }

void MenuRoot::mouseDragEvent(MouseEvent& event) {
  if(current == nullptr || !current->onMouseDrag(event.pos()))
    event.ignore();
  }

void MenuRoot::mouseWheelEvent(MouseEvent& event) {
  if(current != nullptr) {
    if(event.delta > 0)
      current->onKeyboard(KeyCodec::Forward);
    else if(event.delta < 0)
      current->onKeyboard(KeyCodec::Back);
    } else {
    event.ignore();
    }
  }

void MenuRoot::keyRepeatEvent(Tempest::KeyEvent& e) {
  if(current == nullptr) {
    e.ignore();
    return;
    }

  if(e.key == Event::K_A || e.key == Event::K_Left)
    current->onKeyboard(KeyCodec::Left);
  else if(e.key == Event::K_D || e.key == Event::K_Right)
    current->onKeyboard(KeyCodec::Right);
  else if(e.key == Event::K_W || e.key == Event::K_Up)
    current->onKeyboard(KeyCodec::Forward);
  else if(e.key == Event::K_S || e.key == Event::K_Down)
    current->onKeyboard(KeyCodec::Back);
  }

void MenuRoot::keyDownEvent(KeyEvent& e) {
  const float scale = GameHost::inst().widgetInterfaceScale(this);
  const size_t sz = std::extent_v<decltype(cheatCode)>;
  for(size_t i = 1; i < sz; ++i)
    cheatCode[i - 1] = cheatCode[i];
  cheatCode[sz - 1] = e.key;
  if(cheatCode[0] == Event::K_M &&
     cheatCode[1] == Event::K_A &&
     cheatCode[2] == Event::K_R &&
     cheatCode[3] == Event::K_V &&
     cheatCode[4] == Event::K_I &&
     cheatCode[5] == Event::K_N) {
    GameHost::inst().setMarvinEnabled(true);
    auto& fnt = Resources::font(scale);
    GameHost::inst().emitPrintScreen("MARVIN-MODE", 2, 4, 1, fnt);
    }

  if(cheatCode[sz - 2] == Event::K_4 &&
     cheatCode[sz - 1] == Event::K_2) {
    GameHost::inst().setMarvinEnabled(false);
    auto& fnt = Resources::font(scale);
    GameHost::inst().emitPrintScreen("WHAT WAS THE QUESTION?", 2, 4, 1, fnt);
    }

  if(current != nullptr) {
    if(e.key == Event::K_W || e.key == Event::K_Up)
      current->onKeyboard(KeyCodec::Forward);
    else if(e.key == Event::K_S || e.key == Event::K_Down)
      current->onKeyboard(KeyCodec::Back);
    else if(e.key == Event::K_A || e.key == Event::K_Left)
      current->onKeyboard(KeyCodec::Left);
    else if(e.key == Event::K_D || e.key == Event::K_Right)
      current->onKeyboard(KeyCodec::Right);
    else if(e.key == Event::K_Return)
      current->onKeyboard(KeyCodec::ActionGeneric);
    else if(e.key == Event::K_Delete)
      current->onKeyboard(KeyCodec::K_Del);
    else if(e.key == Event::K_ESCAPE || keyCodec.tr(e) == current->keyClose())
      popMenu();
    }
  }
