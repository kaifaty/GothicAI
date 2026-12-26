#pragma once

#include "npc.h"
#include "game/archerai.h"
#include "world/objects/archer.h"

struct Npc::RangedState final {
  Archer        arch;
  ArcherAi      archAi;
  Tempest::Vec3 aimDirPrev  = {};  // the manual aim's last direction (a turn shakes it)
  float         reloadTempo = 1;   // how fast the reload plays (set on the model)
  bool          manualAim   = false;
  Tempest::Vec3 manualPoint = {};
  Tempest::Vec2 manualSway  = {};
  Tempest::Vec2 manualTremor = {};
  Tempest::Vec3 manualShake  = {};
  float         stanceCrouch = 0;
  float         stancePeek   = 0;
  float         stanceCant   = 0;
  float         stanceWalk   = 0;
  bool          stanceWalkStopped = false;
  Tempest::Vec3 stanceLook   = {};
  uint32_t      quiverCacheInvVer = 0;
  int           quiverCacheTaken  = -1;
  const Item*   quiverCacheBow    = nullptr;
  const void*   quiverCacheBody   = nullptr;
  const void*   quiverCacheSkel   = nullptr;
  bool          quiverCacheOn     = false;
  };
