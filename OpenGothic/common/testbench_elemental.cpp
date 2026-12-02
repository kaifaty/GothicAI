#include "testbench_internal.h"

#include <cmath>
#include <cstdlib>

#include "graphics/envfield.h"
#include "graphics/worldview.h"
#include "physics/elementalfield.h"
#include "world/objects/npc.h"
#include "world/world.h"

namespace testbench_detail {

namespace {

Tempest::Vec3 heroOffsetPos(World& w, float fwdCm, float rightCm) {
  auto* pl = w.player();
  if(pl == nullptr)
    return {rightCm, 0.f, fwdCm};
  const auto  pos = pl->position();
  const float yaw = pl->rotationRad();
  const float fx  = std::cos(yaw);
  const float fz  = std::sin(yaw);
  const float rx  = std::sin(yaw);
  const float rz  = -std::cos(yaw);
  return {pos.x + fx * fwdCm + rx * rightCm,
          pos.y,
          pos.z + fz * fwdCm + rz * rightCm};
  }

std::string elementalFields(const WorldView* wv) {
  if(wv == nullptr)
    return "\"field\":false";
  const auto fs = wv->elementalField().stats();
  const auto es = wv->envField().stats();
  return "\"field\":true,\"enabled\":" + std::string(fs.enabled ? "true" : "false") +
         ",\"active_cells\":" + std::to_string(fs.activeCells) +
         ",\"burning_cells\":" + std::to_string(fs.burningCells) +
         ",\"frozen_cells\":" + std::to_string(fs.frozenCells) +
         ",\"burned_cells\":" + std::to_string(fs.burnedCells) +
         ",\"tick_us\":" + std::to_string(fs.tickUs) +
         ",\"gpu_active\":" + std::string(es.active ? "true" : "false") +
         ",\"gpu_allocated\":" + std::string(es.allocated ? "true" : "false") +
         ",\"gpu_uploads\":" + std::to_string(es.uploads) +
         ",\"gpu_upload_us\":" + std::to_string(es.uploadUs) +
         ",\"vram_bytes\":" + std::to_string(es.vramBytes);
  }

} // namespace

// Test bench command for Stage 3 ElementalField + EnvField (docs/physics-fx-architecture.md):
//   elemental on|off|default|clear|stats
//   elemental fire  [radiusCm] [fwdCm] [rightCm] [intensity]
//   elemental frost [radiusCm] [fwdCm] [rightCm] [intensity]
//   elemental water [radiusCm] [fwdCm] [rightCm] [wetness]
bool elementalCommand(const std::vector<std::string>& a, World& w) {
  if(a.size() < 2 || a[0] != "elemental")
    return false;

  auto* wv = w.view();

  if(a[1] == "on" || a[1] == "1") {
    ElementalCfg::setBenchSwitch(1);
    return true;
    }
  if(a[1] == "off" || a[1] == "0") {
    ElementalCfg::setBenchSwitch(0);
    return true;
    }
  if(a[1] == "default") {
    ElementalCfg::setBenchSwitch(-1);
    return true;
    }
  if(a[1] == "clear") {
    if(wv != nullptr) {
      wv->elementalField().clear();
      wv->envField().clear();
      }
    return true;
    }
  if(a[1] == "stats") {
    event("elemental_stats", elementalFields(wv));
    return true;
    }
  if(a[1] == "fire" || a[1] == "frost" || a[1] == "water") {
    const float rad   = a.size() > 2 ? std::strtof(a[2].c_str(), nullptr) : 320.f;
    const float fwd   = a.size() > 3 ? std::strtof(a[3].c_str(), nullptr) : 260.f;
    const float right = a.size() > 4 ? std::strtof(a[4].c_str(), nullptr) : 0.f;
    const float str   = a.size() > 5 ? std::strtof(a[5].c_str(), nullptr) : 1.0f;
    const auto  pos   = heroOffsetPos(w, fwd, right);
    if(wv != nullptr) {
      if(a[1] == "fire")
        wv->elementalField().addFire(pos, rad, str, 1.f);
      else if(a[1] == "frost")
        wv->elementalField().addFrost(pos, rad, str);
      else
        wv->elementalField().addWater(pos, rad, str);
      }
    return true;
    }

  arenaAbort("elemental expects on|off|default|clear|stats|fire|frost|water");
  return true;
  }

} // namespace testbench_detail
