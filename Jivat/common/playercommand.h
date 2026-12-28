#pragma once

// Movement and look requested for one simulation step.
struct PlayerCommand {
  float forward = 0;     // -1..1 from back to ahead
  float strafe  = 0;     // -1..1 from left to right
  bool  run     = false;
  bool  jump    = false; // one press, consumed this step
  float turn    = 0;     // degrees of yaw this step, positive to the right
  float pitch   = 0;     // degrees of tilt this step, positive looks down
  };
