#include "shaders.h"

#include <Tempest/Log>
#include <chrono>

#include "loadprobe.h"
#include "utils/workers.h"

using namespace Tempest;

void Shaders::startWarmup(Warmup targets) {
  if(!isVulkanBackend() || warmup.valid())
    return;

  // The first lighting pass has already waited for shader compilation. Only shader-owned
  // pipelines and attachment formats cross the thread boundary.
  try {
    warmup = std::async(std::launch::async, [this,targets] {
      Workers::setThreadName("PSO warmup");
      try {
        warmPipelines(targets);
        }
      catch(const std::exception& e) {
        Log::i("Pipeline warmup stopped: ",e.what());
        }
      });
    }
  catch(const std::exception& e) {
    Log::i("Pipeline warmup unavailable: ",e.what());
    }
  }

void Shaders::warmPipelines(const Warmup& targets) {
  const auto start = std::chrono::steady_clock::now();
  unsigned built = 0;
  for(auto p : {targets.sun,targets.ambient,targets.lamps}) {
    if(stopWarmup.load(std::memory_order_relaxed))
      break;
    if(p && p->prewarm({targets.hdr},targets.depth))
      ++built;
    }
  if(LoadProbe::enabled())
    Log::i("[loadprobe-warm] built=",built," elapsed_ms=",LoadProbe::msSince(start));
  }
