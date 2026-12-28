#pragma once

#include "texturebudget.h"
#include "textureflow.h"

#include <array>
#include <cstdint>

namespace ResourceTypes {

struct TextureStats {
  uint64_t liveBytes = 0, retiredBytes = 0, peakBytes = 0;
  uint64_t count = 0, evicted = 0, reloaded = 0;
  uint64_t fullBytes = 0, tailBytes = 0, promoted = 0, demoted = 0;
  uint64_t promotionQueue = 0, nearTailCount = 0;
  double nearTailSeconds = 0;
  uint64_t fullRing2Bytes = 0;
  // live bytes by first resident level: 0..4, the last one 5 and coarser
  std::array<uint64_t,6> levelBytes{};
  // wanted textures resident coarser than the wanted level, or missing, and their texture-seconds
  uint64_t shortfallCount = 0;
  double shortfallSeconds = 0;
  uint64_t loadsInFlight = 0;
  // diagnostic totals: demand calls, full requeues of every record, loads started
  uint64_t demandCalls = 0, requeues = 0, loadsStarted = 0;
  std::array<uint64_t,4> sourceBytes{}, sourceFullBytes{};
  std::array<uint64_t,4> categoryBytes{}, categoryCount{};
  // view jumps (completeTextureJump): how many, how many have not reached a zero shortfall (the next jump came
  // first, or still open), the longest synchronous completion and the longest time to a zero shortfall
  uint64_t jumps = 0, jumpsOpen = 0;
  double jumpSyncMsMax = 0, jumpZeroMsMax = 0;
  // the memory budget (texturebudget.h), at the last evaluation: the device's budget and this process's usage,
  // the working target and where it came from, the LRU budget of unrequested textures
  TextureBudget::Device device;
  uint64_t targetBytes = 0, budgetBytes = 0;
  TextureBudget::Source targetSource = TextureBudget::Source::Default;
  // the stage above the target, the deepest so far, the seconds on each stage, and the bytes the demanded
  // textures would take at stage 0 and at the current stage, D(0) and D(stage)
  uint32_t stage = 0, stageDeepest = 0;
  std::array<double,TextureBudget::MaxStage+1> stageSeconds{};
  uint64_t stageBytes0 = 0, stageBytes = 0;
  // step 4 (textureflow.h): the shortfall by state, the visible shortfall, latencies, bursts, bytes in flight
  TextureFlow::Summary flow;
  };

}
