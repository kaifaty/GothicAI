#pragma once

#include "worldsound.h"
#include "physics/dynamicworldtypes.h"

struct WorldSound::Effect {
  Tempest::SoundEffect eff;
  Tempest::Vec3        pos;
  float                vol     = 1.f;
  float                occ     = 1.f;
  float                maxDist = 0.f;
  bool                 loop    = false;
  bool                 active  = true;
  bool                 ambient = false;
  bool                 muffled = false;
  DynamicWorldTypes::OcclusionCache occlusion;
  // Headless and benchmark effects share gameplay timing. Rendered benchmarks also play eff.
  World*               simulationWorld = nullptr;
  uint64_t             simulationDuration = 0;
  uint64_t             simulationStartedAt = 0;
  bool                 simulationPlaying = false;

  bool isEmpty() const;
  bool isFinished() const;
  uint64_t timeLength() const;
  void play();
  void setOcclusion(float occ);
  void setVolume(float v);
  void setMuffled(bool m);
  };

struct WorldSound::WorldEffDebugSnapshot {
  bool     active           = false;
  uint64_t restartTimeout   = 0;
  size_t   pending0         = 0;
  size_t   pending1         = 0;
  bool     currentEmpty     = true;
  bool     inActiveList     = false;
  bool     queuedReactivate = false;
  size_t   nextReactivated  = kInvalidIdx;
  };
