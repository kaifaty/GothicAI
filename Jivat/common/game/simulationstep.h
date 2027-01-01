#pragma once

#include <cstdint>
#include <functional>

class PlayerControl;

// Shared CPU phases for the rendered game and the headless native simulation. UI work may be
// inserted at its existing phase, without duplicating world, movement or animation advancement.
namespace SimulationStep {
  // Timer, observation and world updates shared by every attempted step.
  bool worldStep(uint64_t dt);
  // When terrain is pending, retry next frame without calling finishStep.
  bool worldPlayerStep(uint64_t dt, PlayerControl& player, const std::function<void()>& afterFocus = {});
  bool finishStep(uint64_t dt, PlayerControl& player, const std::function<void()>& updateCamera = {});
  // Normal player-follow camera without UI; preserves listener/perception range in a quiet arena.
  void observerCamera(uint64_t dt);

  // Returns true if the headless caller must skip this world step. The callback
  // joins the loader and restores the player, or throws on a failed load.
  bool holdHeadlessFrame(PlayerControl& player, const std::function<void()>& finishLoad);

  // F9/F10 runtime state. MainWindow uses the instance directly; tests drive the same
  // production transitions. `prepare()` consumes a pending single step exactly once.
  class FramePacing {
    public:
      void togglePause();
      void requestSingleStep();
      bool suspended() const { return mode==Mode::Suspended; }
      uint64_t prepare(uint64_t rawDt);

    private:
      enum class Mode : uint8_t { Running, Suspended, Step };
      Mode mode = Mode::Running;
    };
  }
