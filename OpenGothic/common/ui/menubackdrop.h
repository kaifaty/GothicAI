#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "modkit/modui_screens.h"

class GameSession;

// The live world behind the main menu. It is loaded on a thread of its own while the menu already works, and the
// menu keeps its picture until then. The world is a scenery (GameSession::Scenery), not a game, and never leaves this
// class for the game's slot: Gothic shows the renderer its view and camera, nobody else sees it.
//
// The package of the game names the world and its places in the main menu's screen (`back_world`, `back_scenes`).
// OPENGOTHIC_MENU_WORLD=0 turns it off, OPENGOTHIC_MENU_SCENE=<id> picks the place.
class MenuBackdrop final {
  public:
    MenuBackdrop();
    ~MenuBackdrop();

    // not turned off, and the screen has a world and places in it; null: no
    static bool availableFor(const modkit::UiScreenDef* screen);
    // true on the loading thread: what the start of a new game shows or plays is held back
    static bool isLoadingThread();
    // a step of the loading; throws if the load is cancelled
    static void checkpoint();

    void start(const modkit::UiScreenDef& screen);
    bool isLoading() const { return state.load()==State::Loading; }
    // main thread: puts the loaded world on the screen; true once, at that moment
    bool show();
    // the world on the screen, or null
    auto scene() const -> GameSession* { return shown.load(); }
    // main thread: takes it off the screen; the caller drops it, on any thread
    auto hide() -> std::unique_ptr<GameSession>;
    // stops the load and drops the session; any thread, also several at once: `sync` gives the thread one owner.
    // Returns when nothing is left
    void cancel();

    // how dark the menu keeps the screen: 1 until the world is shown and its character stands, then it fades to 0
    static float darkness();

    // one step of the world on the screen; false: the step waits for the terrain
    bool tick(uint64_t dt);

  private:
    enum class State : uint8_t { Idle, Loading, Ready, Shown, Failed };

    void load() noexcept;

    std::mutex                   sync;    // the thread, its join and the session
    std::thread                  th;
    std::atomic<State>           state{State::Idle};
    std::atomic_bool             stop{false};
    std::unique_ptr<GameSession> session;
    std::atomic<GameSession*>    shown{nullptr};
    std::string                  world;   // what the thread loads; unchanged until it is joined
    modkit::UiSceneDef           place;
    uint64_t                     startedAt = 0;
    uint64_t                     settling  = 0; // ms of the world in the dark
  };
