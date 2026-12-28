#pragma once

#include "gamescript.h"
#include "graphics/renderer.h"
#include "resourcetypes.h"

#include <Tempest/CommandBuffer>
#include <Tempest/Device>
#include <Tempest/Fence>
#include <Tempest/Swapchain>
#include <Tempest/TextureAtlas>
#include <Tempest/VectorImage>
#include <Tempest/Window>

#include <array>
#include <filesystem>
#include <string_view>

class GameScene;

class GameWindow final : public Tempest::Window {
  public:
    GameWindow(Tempest::Device& device, GameScene& game, const std::filesystem::path& slot,
               const std::filesystem::path& scriptFile = {});
    ~GameWindow() override;

    int exitCode() const { return failed ? 1 : 0; }

  private:
    void render() override;
    void resizeEvent(Tempest::SizeEvent&) override;
    void keyDownEvent(Tempest::KeyEvent& event) override;
    void keyUpEvent(Tempest::KeyEvent& event) override;
    void mouseDownEvent(Tempest::MouseEvent& event) override;
    void mouseUpEvent(Tempest::MouseEvent& event) override;
    void mouseDragEvent(Tempest::MouseEvent& event) override;
    void focusEvent(Tempest::FocusEvent& event) override;
    void closeEvent(Tempest::CloseEvent& event) override;

    void setViewport();
    void updateHud(int width, int height);
    void captureFrame(Tempest::Attachment& frame);
    void waitIdle();
    void press(const Tempest::KeyEvent& event);
    void sendKey(std::string_view key);
    void quit();

    Tempest::Device&      device;
    GameScene&            game;
    std::filesystem::path slot;
    GameScript            script;
    Tempest::Swapchain    swapchain;
    Tempest::Attachment   offscreen;
    Tempest::Fence        fence[ResourceTypes::MaxFramesInFlight];
    Tempest::CommandBuffer commands[ResourceTypes::MaxFramesInFlight];
    Renderer              renderer;
    Tempest::TextureAtlas atlas;
    Tempest::VectorImage::Mesh hud[ResourceTypes::MaxFramesInFlight];
    std::array<bool,ResourceTypes::MaxFramesInFlight> hudReady{};
    bool                  capture = false;
    unsigned              nextCapture = 1;
    uint8_t               frameId = 0;
    uint64_t              lastFrame = 0;
    uint64_t              lastMinute = 1440;
    bool                  started = false;
    bool                  quitting = false;
    bool                  failed = false;
    bool                  looking = false;
    Tempest::Point        lastMouse;
    std::array<bool,Tempest::Event::K_Last> held{};
  };
