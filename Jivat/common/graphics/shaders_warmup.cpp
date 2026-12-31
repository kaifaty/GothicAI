#include "shaders.h"

#include <Tempest/Log>
#include <chrono>
#include <cstdlib>
#include <string_view>

#include "loadprobe.h"
#include "utils/workers.h"

using namespace Tempest;

void Shaders::startWarmup(Warmup targets) {
  const char* flag = std::getenv("JIVAT_PIPELINE_WARMUP");
  if(!flag || std::string_view(flag)!="1" || !isVulkanBackend() || warmup.valid())
    return;

  // The compiler publishes the shader members. Only the worker waits here. The renderer
  // can still use every pipeline on demand, even during a world transition.
  targets.history = DrawCommands::treeHistoryEnabled();
  try {
    warmup = std::async(std::launch::async, [this,targets] {
      Workers::setThreadName("PSO warmup");
      deferredCompilation.wait();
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
  using F = TextureFormat;
  using Clock = std::chrono::steady_clock;
  const auto start = Clock::now();
  const auto deadline = start + std::chrono::seconds(2);
  unsigned built = 0;
  auto available = [&] {
    return !stopWarmup.load(std::memory_order_relaxed) && built<16 && Clock::now()<deadline;
    };
  auto prepare = [&](const RenderPipeline* p, std::initializer_list<F> colors, F depth = F::Undefined) {
    if(p && available() && p->prewarm(colors,depth))
      ++built;
    };

  // Catalogue in first-use order. Each reference selects this build's complete shader
  // and render state, including reflected vertex and resource layouts. Only attachment
  // formats remain to be supplied. No native handles or driver data cross builds.
  prepare(&skyTransmittance,{targets.lut});
  prepare(&skyMultiScattering,{targets.lut});
  prepare(&skyViewLut,{F::RGBA32F});
  prepare(&skyViewCldLut,{F::RGBA32F});

  const auto history = [&](const RenderPipeline* p) {
    if(opts.doMaterialMaps)
      prepare(p,{F::RGBA8,F::R32U,F::RGBA8,targets.motion,F::R32U},targets.depth);
    else
      prepare(p,{F::RGBA8,F::R32U,targets.motion,F::R32U},targets.depth);
    };
  // Animated textures use the slot path even on a bindless device. Use the same
  // normalized key and the same cache as DrawCommands, without loading any textures.
  Material slot;
  if(targets.history && available()) {
    slot.alpha = Material::Solid;
    history(materialPipeline(slot,DrawCommands::Movable,T_HistoryGBuffer,false));
    }
  prepare(targets.sun,{targets.hdr},targets.depth);
  prepare(targets.lamps,{targets.hdr},targets.depth);
  if(targets.clouds) {
    prepare(&cloudMarch,{F::RGBA16F});
    prepare(&cloudResolve,{F::RGBA16F});
    }
  if(available()) {
    slot.alpha = Material::Transparent;
    prepare(materialPipeline(slot,DrawCommands::Movable,T_Main,false),{targets.hdr,F::R8},targets.depth);
    }

  // First transition out of a built-up area.
  if(targets.history) {
    history(&grassFlora[1]);
    history(&grass[1]);
    history(&grassMesh[1]);
    }
  if(LoadProbe::enabled())
    Log::i("[loadprobe-warm] built=",built," elapsed_ms=",LoadProbe::msSince(start));
  }
