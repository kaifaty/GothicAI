#include "testbench_internal.h"

#include <cmath>
#include <cstdlib>

#include "graphics/pfx/firehaze.h"
#include "graphics/pfx/gpuparticles.h"
#include "graphics/worldview.h"
#include "world/objects/npc.h"
#include "world/world.h"

namespace testbench_detail {

namespace {

Tempest::Vec3 heroOffsetPos(World& w, float fwdCm, float upCm, float rightCm) {
  auto* pl = w.player();
  if(pl == nullptr)
    return {rightCm, upCm, fwdCm};
  const auto  pos = pl->position();
  const float yaw = pl->rotationRad();
  const float fx  = std::sin(yaw);
  const float fz  = std::cos(yaw);
  const float rx  = -std::cos(yaw);
  const float rz  = std::sin(yaw);
  return {pos.x + fx * fwdCm + rx * rightCm,
          pos.y + upCm,
          pos.z + fz * fwdCm + rz * rightCm};
  }

std::string gpuPfxFields(const GpuParticles* gp) {
  if(gp == nullptr)
    return "\"pool\":false";
  const auto& s = gp->stats();
  return "\"pool\":true,\"enabled\":" + std::string(s.enabled ? "true" : "false") +
         ",\"initialized\":" + std::string(s.initialized ? "true" : "false") +
         ",\"active\":" + std::string(s.active ? "true" : "false") +
         ",\"capacity\":" + std::to_string(s.capacity) +
         ",\"last_cmds\":" + std::to_string(s.lastFrameCmds) +
         ",\"last_spawn\":" + std::to_string(s.lastFrameSpawn) +
         ",\"total_spawned\":" + std::to_string(s.totalSpawned) +
         ",\"total_dropped\":" + std::to_string(s.totalDropped) +
         ",\"sim_us\":" + std::to_string(s.simUs) +
         ",\"vram_bytes\":" + std::to_string(s.vramBytes) +
         ",\"bench_emitters\":" + std::to_string(s.benchEmitters);
  }

} // namespace

// Test bench command for Stage 1 GPU particle pool (docs/physics-fx-architecture.md):
//   gpupfx on|off|default
//   gpupfx clear
//   gpupfx burst <kind> <count> [fwdCm upCm rightCm]
//   gpupfx emitter <kind> <rate> [fwdCm upCm rightCm]
//   gpupfx stats
bool gpuPfxCommand(const std::vector<std::string>& a, World& w) {
  if(a.size() < 2 || a[0] != "gpupfx")
    return false;

  auto* gp = w.view() != nullptr ? w.view()->gpuParticles() : nullptr;

  if(a[1] == "on" || a[1] == "1") {
    GpuPfx::setBenchSwitch(1);
    return true;
    }
  if(a[1] == "off" || a[1] == "0") {
    GpuPfx::setBenchSwitch(0);
    return true;
    }
  if(a[1] == "default") {
    GpuPfx::setBenchSwitch(-1);
    return true;
    }
  if(a[1] == "clear") {
    if(gp != nullptr) {
      gp->clearBenchEmitters();
      gp->clear();
      }
    return true;
    }
  if(a[1] == "stats") {
    event("gpupfx_stats", gpuPfxFields(gp));
    return true;
    }
  if(a[1] == "burst" || a[1] == "emitter") {
    if(a.size() < 4)
      arenaAbort("gpupfx burst/emitter expects <kind> <count|rate> [fwdCm upCm rightCm]");
    GpuPfx::Kind kind = GpuPfx::Kind::Sparks;
    if(!GpuPfx::parseKind(a[2], kind))
      arenaAbort("gpupfx unknown kind: " + a[2]);
    const float amount  = std::strtof(a[3].c_str(), nullptr);
    const float fwdCm   = a.size() > 4 ? std::strtof(a[4].c_str(), nullptr) : 240.f;
    const float upCm    = a.size() > 5 ? std::strtof(a[5].c_str(), nullptr) : 110.f;
    const float rightCm = a.size() > 6 ? std::strtof(a[6].c_str(), nullptr) : 0.f;
    const auto  pos     = heroOffsetPos(w, fwdCm, upCm, rightCm);
    if(gp != nullptr) {
      if(a[1] == "burst") {
        const uint32_t cnt = uint32_t(std::max(0.f, amount));
        gp->emit(GpuPfx::preset(kind, pos, cnt));
        } else {
        gp->addBenchEmitter(kind, pos, std::max(0.f, amount));
        }
      }
    return true;
    }
  arenaAbort("gpupfx expects on|off|default|clear|burst|emitter|stats");
  return true;
  }

// Test bench command for automatic refractive heat shimmer above open fires:
//   firehaze on|off|default|stats
bool fireHazeCommand(const std::vector<std::string>& a, World& w) {
  if(a.size() < 2 || a[0] != "firehaze")
    return false;
  if(a[1] == "on" || a[1] == "1") {
    FireHaze::setBenchSwitch(1);
    return true;
    }
  if(a[1] == "off" || a[1] == "0") {
    FireHaze::setBenchSwitch(0);
    return true;
    }
  if(a[1] == "default") {
    FireHaze::setBenchSwitch(-1);
    return true;
    }
  if(a[1] == "stats") {
    const auto* wv = w.view();
    if(wv == nullptr) {
      event("firehaze_stats", "\"view\":false");
      return true;
      }
    const auto s = wv->fireHazeStats(0);
    event("firehaze_stats",
          "\"view\":true,\"enabled\":" + std::string(s.enabled ? "true" : "false") +
          ",\"active_slots\":" + std::to_string(s.activeSlots) +
          ",\"candidates\":" + std::to_string(s.candidates) +
          ",\"explicit_hazes\":" + std::to_string(s.explicitHazes) +
          ",\"has_haze\":" + std::string(s.hasHaze ? "true" : "false"));
    return true;
    }
  arenaAbort("firehaze expects on|off|default|stats");
  return true;
  }

} // namespace testbench_detail
