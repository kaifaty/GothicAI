#include "gamewindow.h"

#include "gamescene.h"
#include "freescene.h"
#include "modkit/hotkey.h"

#include <Tempest/Application>
#include <Tempest/Log>
#include <Tempest/SystemApi>

#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <string>

using namespace Tempest;

GameWindow::GameWindow(Device& device, GameScene& game, const std::filesystem::path& slot,
                       const std::filesystem::path& scriptFile)
  : Tempest::Window(Normal), device(device), game(game), slot(slot), script(scriptFile),
    swapchain(SystemApi::isOffscreen() ? Swapchain() : Swapchain(device,hwnd())) {
  if(SystemApi::isOffscreen()) {
    if(!script.active())
      throw std::runtime_error("Offscreen mode requires --script");
    offscreen = device.attachment(TextureFormat::RGBA8,640,480);
    }
  setViewport();
  renderer.onWorldChanged();
  setFocus(true);
  }

GameWindow::~GameWindow() {
  waitIdle();
  }

void GameWindow::waitIdle() {
  for(auto& f:fence)
    f.wait();
  device.waitIdle();
  }

void GameWindow::setViewport() {
  const auto width  = offscreen.isEmpty() ? swapchain.w() : uint32_t(offscreen.w());
  const auto height = offscreen.isEmpty() ? swapchain.h() : uint32_t(offscreen.h());
  if(width>0 && height>0)
    game.scene().camera().setViewport(width,height);
  }

void GameWindow::resizeEvent(SizeEvent&) {
  if(offscreen.isEmpty()) {
    waitIdle();
    swapchain.reset();
    setViewport();
    }
  }

void GameWindow::render() {
  if(quitting)
    return;
  try {
    auto& sync = fence[frameId];
    sync.wait();
    const bool scripted = script.active();
    if(scripted && started) {
      if(!script.step(game,[this](std::string_view key) { sendKey(key); }))
        quit();
      if(quitting)
        return;
      }

    const uint64_t now = Application::tickCount();
    const uint64_t dt = !started ? 0 : (scripted ? 16 : std::min<uint64_t>(now-lastFrame,100));
    lastFrame = now;
    auto& scene = game.scene();
    auto& camera = scene.camera();
    camera.moveFree(dt,held[Event::K_A],held[Event::K_D],
                    float(held[Event::K_E])-float(held[Event::K_Q]),
                    float(held[Event::K_W])-float(held[Event::K_S]));
    if(scripted)
      held.fill(false);
    scene.tick(dt);
    scene.updateLandscape();
    Resources::resetRecycled(frameId);

    const uint64_t minute = (scene.time()/60000)%1440;
    if(minute!=lastMinute) {
      char title[160];
      std::snprintf(title,sizeof(title),"%02u:%02u   |   F2 Reload   F3 Restart   F4 Save   F5 Load   Esc Exit   |   %s",
                    unsigned(minute/60),unsigned(minute%60),game.id().c_str());
      setWindowTitle(title);
      lastMinute = minute;
      }

    auto& output = offscreen.isEmpty() ? swapchain[swapchain.currentImage()] : offscreen;
    auto& cmd = commands[frameId];
    {
      auto encoder = cmd.startEncoding(device);
      renderer.draw(output,encoder,frameId,*scene.view(),camera);
    }
    sync = device.submit(cmd);
    if(offscreen.isEmpty())
      device.present(swapchain);
    frameId = uint8_t((frameId+1u)%Resources::MaxFramesInFlight);
    started = true;
    }
  catch(const SwapchainSuboptimal&) {
    waitIdle();
    swapchain.reset();
    setViewport();
    }
  catch(const std::exception& e) {
    Log::e("game: ",e.what());
    failed = true;
    quit();
    }
  }

void GameWindow::press(const KeyEvent& event) {
  const auto key = event.key;
  if(key==Event::K_ESCAPE)
    return quit();
  std::string action;
  if(event.modifier==Event::M_NoModifier) {
    if(key>=Event::K_F2 && key<=Event::K_F10)
      action = std::string("F")+std::to_string(key-Event::K_F1+1);
    else {
      if(key<Event::K_Last)
        held[key] = true;
      return;
      }
    }
  else if(event.modifier==Event::M_Alt) {
    if(key>=Event::K_1 && key<=Event::K_9)
      action = std::string("Alt+")+char('1'+(key-Event::K_1));
    else if(key>=Event::K_A && key<=Event::K_Z)
      action = std::string("Alt+")+char('A'+(key-Event::K_A));
    }

  if(action.empty())
    return;
  // A restart replaces both the camera and the GPU resources. Loading a slot
  // changes the viewpoint and the clock, invalidating the renderer's history.
  const bool reset = action=="F3" || action=="F5";
  if(reset)
    waitIdle();
  if(!gameCommand(game,action,slot) && script.active())
    throw std::runtime_error("Unbound hotkey: "+action);
  if(reset) {
    setViewport();
    renderer.onWorldChanged();
    }
  lastMinute = 1440;
  }

void GameWindow::sendKey(std::string_view key) {
  if(key=="Esc")
    return press(KeyEvent(Event::K_ESCAPE));
  if(key.size()==1 && std::string_view("WASDQE").find(key)!=std::string_view::npos)
    return press(KeyEvent(Event::KeyType(Event::K_A+(key[0]-'A'))));
  if(key=="F10")
    return press(KeyEvent(Event::K_F10));
  if(key.size()==2 && key[0]=='F' && key[1]>='2' && key[1]<='9')
    return press(KeyEvent(Event::KeyType(Event::K_F2+(key[1]-'2'))));
  if(key.starts_with("Alt+") && modkit::isAllowedModHotkey(key)) {
    const char c = key.back();
    const auto code = c>='A' ? Event::K_A+(c-'A') : Event::K_0+(c-'0');
    return press(KeyEvent(Event::KeyType(code),Event::M_Alt));
    }
  throw std::runtime_error("Unknown game key: "+std::string(key));
  }

void GameWindow::keyDownEvent(KeyEvent& event) {
  if(script.active())
    return;
  try {
    press(event);
    }
  catch(const std::exception& e) {
    Log::e("game: ",e.what());
    setWindowTitle(e.what());
    lastMinute = (game.scene().time()/60000)%1440;
    }
  }

void GameWindow::keyUpEvent(KeyEvent& event) {
  if(event.key<Event::K_Last)
    held[event.key] = false;
  }

void GameWindow::mouseDownEvent(MouseEvent& event) {
  if(!script.active() && event.button==Event::ButtonLeft) {
    looking = true;
    lastMouse = event.pos();
    }
  }

void GameWindow::mouseUpEvent(MouseEvent& event) {
  if(event.button==Event::ButtonLeft)
    looking = false;
  }

void GameWindow::mouseDragEvent(MouseEvent& event) {
  if(!looking)
    return;
  auto& camera = game.scene().camera();
  auto spin = camera.spin();
  spin.x = std::clamp(spin.x+float(event.pos().y-lastMouse.y)*0.15f,-89.f,89.f);
  spin.y -= float(event.pos().x-lastMouse.x)*0.15f;
  camera.setSpin(spin);
  lastMouse = event.pos();
  }

void GameWindow::focusEvent(FocusEvent& event) {
  if(!event.in) {
    held.fill(false);
    looking = false;
    }
  }

void GameWindow::closeEvent(CloseEvent& event) {
  if(script.active() && !quitting)
    failed = true;
  quit();
  Tempest::Window::closeEvent(event);
  }

void GameWindow::quit() {
  if(!quitting) {
    quitting = true;
    SystemApi::exit();
    }
  }
