#include "rpg_world_startup.h"

#include "contentregistry.h"
#include "game/gamerules.h"
#include "game/gametime.h"
#include "utils/ascii.h"
#include "world/objects/npc.h"
#include "world/startupfloor.h"
#include "world/world.h"

#include <cmath>
#include <string>
#include <unordered_set>

namespace modkit {
namespace {

std::string_view worldStem(std::string_view raw) noexcept {
  if(const size_t colon = raw.rfind(':'); colon != std::string_view::npos)
    raw.remove_prefix(colon + 1);
  if(const size_t slash = raw.find_last_of("/\\"); slash != std::string_view::npos)
    raw.remove_prefix(slash + 1);
  if(const size_t dot = raw.rfind('.'); dot != std::string_view::npos)
    raw = raw.substr(0, dot);
  return raw;
  }

bool eqIgnoreCase(std::string_view a, std::string_view b) noexcept {
  if(a.size() != b.size())
    return false;
  for(size_t i = 0; i < a.size(); ++i)
    if(GothicText::asciiLower(a[i]) != GothicText::asciiLower(b[i]))
      return false;
  return true;
  }

bool matchesWorld(std::string_view defWorldId, std::string_view currentStem, bool isFirstWorld) noexcept {
  if(defWorldId.empty())
    return true;
  if(eqIgnoreCase(defWorldId, "startup_global") || eqIgnoreCase(defWorldId, "global"))
    return isFirstWorld;
  return eqIgnoreCase(worldStem(defWorldId), currentStem);
  }

bool guildConditionPasses(std::string_view cond, int32_t heroGuild) noexcept {
  if(cond.empty())
    return true;
  try {
    return std::stoi(std::string(cond)) == heroGuild;
    } catch(...) {
    return true;
    }
  }

} // namespace

WorldStartupResult RpgWorldStartup::run(World& world,
                                        const ContentRegistry& reg,
                                        std::string_view worldName,
                                        bool firstTime,
                                        StartupFloor* floor,
                                        const FlagReaderFn& readFlag,
                                        int32_t currentChapter,
                                        int32_t heroGuild) {
  WorldStartupResult res;
  const std::string_view curStem = worldStem(worldName);
  const WorldDef* wdef = reg.findWorldByFile(worldName);
  const bool isFirstWorld = firstTime;
  std::vector<Npc*> spawnedNpcs;

  auto spawnNpcInstance = [&](size_t sym,
                              const std::optional<Vec3f>& posOpt,
                              std::string_view waypoint,
                              float yaw) -> Npc* {
    if(sym == size_t(-1))
      return nullptr;
    Npc* spawned = nullptr;
    if(posOpt.has_value() && std::isfinite(posOpt->x) && std::isfinite(posOpt->y) && std::isfinite(posOpt->z)) {
      const Tempest::Vec3 targetPos{posOpt->x, posOpt->y, posOpt->z};
      spawned = world.addNpc(sym, targetPos);
      if(spawned != nullptr) {
        std::optional<float> yawOpt;
        if(std::isfinite(yaw) && yaw != 0.f) {
          yawOpt = yaw;
          spawned->setDirection(yaw);
          spawned->updateTransform();
          }
        res.overrides.push_back(StartupPlacementOverride{spawned->entityId().raw, targetPos, yawOpt});
        }
      } else if(!waypoint.empty() && world.findPoint(waypoint, false) != nullptr) {
      spawned = world.addNpc(sym, waypoint);
      if(spawned != nullptr) {
        if(floor != nullptr && floor->active())
          floor->inserted(*spawned);
        else
          world.rules().fixNpcPosition(*spawned, 0.f, 150.f);
        if(std::isfinite(yaw) && yaw != 0.f) {
          spawned->setDirection(yaw);
          spawned->updateTransform();
          res.overrides.push_back(StartupPlacementOverride{spawned->entityId().raw, std::nullopt, yaw});
          }
        }
      }
    if(spawned != nullptr) {
      ++res.spawnedNpcs;
      spawnedNpcs.push_back(spawned);
      }
    return spawned;
    };

  if(firstTime) {
    if(wdef != nullptr && wdef->initialTime.has_value())
      world.setDayTime(wdef->initialTime->hour, wdef->initialTime->minute);

    // 1. WorldDef::spawns
    if(wdef != nullptr) {
      for(const auto& sp : wdef->spawns) {
        const auto* arch = reg.findNpc(sp.npcId);
        if(arch != nullptr && arch->disabled)
          continue;
        const size_t sym = arch ? size_t(arch->runtimeId) : world.rules().findSymbolIndex(sp.npcId);
        const uint32_t cnt = std::max(1u, sp.count);
        for(uint32_t i = 0; i < cnt; ++i)
          spawnNpcInstance(sym, sp.pos, sp.waypoint, sp.yaw);
        }
      }

    // 2. placements.json (kind == "npc" | "item")
    for(const auto& [id, def] : reg.placements()) {
      (void)id;
      if(def.disabled)
        continue;
      if(def.kind != "npc" && def.kind != "item")
        continue;
      if(!matchesWorld(def.worldId, curStem, isFirstWorld))
        continue;
      if(def.chapter > 0 && currentChapter < def.chapter)
        continue;
      if(!guildConditionPasses(def.guildCondition, heroGuild))
        continue;

      if(def.kind == "npc") {
        const auto* arch = reg.findNpc(def.archetypeId);
        if(arch != nullptr && arch->disabled)
          continue;
        const size_t sym = arch ? size_t(arch->runtimeId) : world.rules().findSymbolIndex(def.archetypeId);
        spawnNpcInstance(sym, def.pos, def.waypoint, def.yaw);
        } else {
        const auto* itemArch = reg.findItem(def.archetypeId);
        if(itemArch != nullptr && itemArch->disabled)
          continue;
        const size_t sym = itemArch ? size_t(itemArch->runtimeId) : world.rules().findSymbolIndex(def.archetypeId);
        if(sym == size_t(-1))
          continue;
        if(def.pos.has_value() && std::isfinite(def.pos->x) && std::isfinite(def.pos->y) && std::isfinite(def.pos->z)) {
          if(world.addItem(sym, Tempest::Vec3{def.pos->x, def.pos->y, def.pos->z}) != nullptr)
            ++res.spawnedItems;
          } else if(!def.waypoint.empty() && world.findPoint(def.waypoint, false) != nullptr) {
          if(world.addItem(sym, def.waypoint) != nullptr)
            ++res.spawnedItems;
          }
        }
      }

    // 3. Initial dead NPCs (B_KILLNPC during startup)
    if(wdef != nullptr && !wdef->initialDeadNpcs.empty()) {
      std::unordered_set<uint32_t> deadRuntimeIds;
      for(const auto& cid : wdef->initialDeadNpcs) {
        if(const auto* arch = reg.findNpc(cid); arch != nullptr && arch->runtimeId != 0)
          deadRuntimeIds.insert(arch->runtimeId);
        else if(const size_t sym = world.rules().findSymbolIndex(cid); sym != size_t(-1))
          deadRuntimeIds.insert(uint32_t(sym));
        }
      if(!deadRuntimeIds.empty()) {
        for(Npc* npc : spawnedNpcs) {
          if(npc == nullptr)
            continue;
          if(deadRuntimeIds.contains(uint32_t(npc->instanceSymbol())) && !npc->isDead()) {
            const int32_t hp = npc->attribute(ATR_HITPOINTS);
            if(hp > 0)
              npc->changeAttribute(ATR_HITPOINTS, -hp, true);
            ++res.killedNpcs;
            }
          }
        }
      }
    }

  // 4. Room guild assignments & mob routines (run on every world enter / INIT_*)
  if(wdef != nullptr) {
    for(const auto& rg : wdef->roomGuilds) {
      std::string_view label = rg.label;
      int32_t guild = rg.guild;
      if(!rg.conditionFlag.empty() && readFlag) {
        if(readFlag(rg.conditionFlag) != rg.expectedValue) {
          label = rg.otherwiseLabel;
          guild = rg.otherwiseGuild;
          }
        }
      if(!label.empty()) {
        world.assignRoomToGuild(label, guild);
        ++res.appliedRooms;
        }
      }
    for(const auto& mr : wdef->mobRoutines) {
      if(mr.name.empty())
        continue;
      world.setMobRoutine(gtime(mr.hour, mr.minute), mr.name, mr.state);
      ++res.appliedMobs;
      }
    }

  return res;
  }

void RpgWorldStartup::applyOverrides(World& world, const std::vector<StartupPlacementOverride>& overrides) {
  for(const auto& ov : overrides) {
    Npc* npc = world.findNpcByEntityId(EntityId{ov.entityRaw});
    if(npc == nullptr)
      continue;
    if(ov.pos.has_value())
      npc->setPosition(*ov.pos);
    if(ov.yaw.has_value())
      npc->setDirection(*ov.yaw);
    npc->updateTransform();
    }
  }

} // namespace modkit
