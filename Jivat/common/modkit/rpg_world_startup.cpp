#include "rpg_world_startup.h"

#include "contentregistry.h"
#include "game/gamerules.h"
#include "game/gametime.h"
#include "modgamerules.h"
#include "modkit_text.h"
#include "modtransaction.h"
#include "rpg_story_programs.h"
#include "world/objects/npc.h"
#include "world/startupfloor.h"
#include "world/waypoint.h"
#include "world/world.h"
#include "world/worldobjects.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <tuple>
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

using detail::eqIgnoreCase;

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

size_t assignRooms(World& world, const WorldDef* wdef, bool neighbour, const RpgWorldStartup::FlagReaderFn& readFlag, bool addon=false) {
  size_t applied = 0;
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
        world.assignRoomToGuild(label, guild, neighbour, addon);
        ++applied;
        }
      }
    }
  return applied;
  }

size_t assignMobRoutines(World& world, const WorldDef* wdef, bool neighbour, bool addon=false) {
  size_t applied = 0;
  if(wdef != nullptr) {
    for(const auto& mr : wdef->mobRoutines) {
      if(mr.name.empty())
        continue;
      world.setMobRoutine(gtime(mr.hour, mr.minute), mr.name, mr.state, neighbour, addon);
      ++applied;
      }
    }
  return applied;
  }

void startRegion(WorldStartupResult& res, World& world, const ContentRegistry& reg,
                 std::string_view worldName, bool firstTime, StartupFloor* floor,
                 const RpgWorldStartup::FlagReaderFn& readFlag, int32_t currentChapter,
                 int32_t heroGuild, const WorldRegions::Region* neighbour, bool transferOnly=false) {
  const std::string_view curStem = worldStem(worldName);
  const WorldDef* wdef = reg.findWorldByFile(worldName);
  const bool isFirstWorld = firstTime && !neighbour;
  const bool addon = neighbour && WorldRegions::isAddon(worldName);
  std::vector<Npc*> spawnedNpcs;
  std::unordered_set<uint32_t> portalVariants;
  if(addon && firstTime) {
    for(const auto& group : world.regionLayout()->npcIdentities())
      if(group.addon)
        for(const auto& id : group.variants)
          if(const auto* arch = reg.findNpc(id))
            portalVariants.insert(arch->runtimeId);
    }

  std::unordered_set<uint32_t> deadRuntimeIds;
  if(firstTime && wdef != nullptr && !wdef->initialDeadNpcs.empty()) {
    for(const auto& cid : wdef->initialDeadNpcs) {
      if(const auto* arch = reg.findNpc(cid); arch != nullptr && arch->runtimeId != 0)
        deadRuntimeIds.insert(arch->runtimeId);
      else if(const size_t sym = world.rules().findSymbolIndex(cid); sym != size_t(-1))
        deadRuntimeIds.insert(uint32_t(sym));
      }
    }

  auto killInitially = [&](Npc& npc) {
    if(npc.isDead())
      return;
    if(npc.handle().flags != NpcFlag(0))
      npc.mutableHandle().flags = NpcFlag(0);
    if(wdef != nullptr) {
      for(const auto& bonusItem : wdef->initialDeadBonusItems) {
        const auto* itemArch = reg.findItem(bonusItem);
        const size_t itemSym = itemArch ? size_t(itemArch->runtimeId) : world.rules().findSymbolIndex(bonusItem);
        if(itemSym != size_t(-1))
          npc.addItem(itemSym, 1);
        }
      }
    const int32_t hp = npc.attribute(ATR_HITPOINTSMAX);
    if(hp > 0)
      npc.changeAttribute(ATR_HITPOINTS, -hp, false);
    if(const ScriptFn deadFn = world.rules().findFunction("ZS_DEAD"); deadFn.isValid())
      npc.startState(deadFn, {});
    ++res.killedNpcs;
    };

  auto placementPosition = [&](const std::optional<Vec3f>& p) -> std::optional<Tempest::Vec3> {
    if(!p || !std::isfinite(p->x) || !std::isfinite(p->y) || !std::isfinite(p->z))
      return std::nullopt;
    const Tempest::Vec3 pos{p->x, p->y, p->z};
    return neighbour ? neighbour->toGlobal(pos)-world.regionOrigin() : pos;
    };
  auto placementWaypoint = [&](std::string_view waypoint, std::string& scoped) -> std::string_view {
    if(neighbour && (eqIgnoreCase(waypoint, "START") || eqIgnoreCase(waypoint, "TOT"))) {
      scoped = std::string(neighbour->world) + (eqIgnoreCase(waypoint, "START") ? "/START" : "/TOT");
      return scoped;
      }
    return waypoint;
    };

  auto spawnNpcInstance = [&](size_t sym,
                              const std::optional<Vec3f>& posOpt,
                              std::string_view waypoint,
                              float yaw) -> Npc* {
    if(sym == size_t(-1))
      return nullptr;
    // Keep an existing resident in the starting region until the first portal visit.
    // Ordinary repeated placements of the same creature still spawn independently.
    if(portalVariants.contains(uint32_t(sym))) {
      auto* resident = world.findNpcByInstance(sym);
      if(resident && resident->instanceSymbol()!=sym) {
        if(transferOnly)
          world.addNpc(sym, waypoint);
        return nullptr;
        }
      }
    if(transferOnly)
      return nullptr;
    // Defer explicit-position spawns until after World::resetPositionToTA(), so position-only
    // spawns in worlds without waypoints/routines are never retired into npcInvalid.
    if(const auto pos = placementPosition(posOpt)) {
      std::optional<float> yawOpt;
      if(std::isfinite(yaw) && yaw != 0.f)
        yawOpt = yaw;
      res.deferredSpawns.push_back(DeferredPositionSpawn{
        sym,
        *pos,
        yawOpt,
        deadRuntimeIds.contains(uint32_t(sym)),
        });
      return nullptr;
      }
    Npc* spawned = nullptr;
    std::string scoped;
    waypoint = placementWaypoint(waypoint, scoped);
    if(!waypoint.empty() && world.findPoint(waypoint, false) != nullptr) {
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
    if(isFirstWorld && wdef != nullptr && wdef->initialTime.has_value())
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
    // Sort by prefix + numeric suffix (e.g. "base_gothic:newworld_2" before "_10") using a
    // strict weak ordering over (prefix, nonNumericFlag, numericValue, fullId).
    std::vector<const PlacementDef*> orderedPlacements;
    orderedPlacements.reserve(reg.placements().size());
    for(const auto& [id, def] : reg.placements()) {
      (void)id;
      if(def.kind != "npc" && (transferOnly || def.kind != "item"))
        continue;
      if(neighbour && def.worldId.empty())
        continue;
      if(!matchesWorld(def.worldId, curStem, isFirstWorld))
        continue;
      orderedPlacements.push_back(&def);
      }
    struct PlacementSortKey {
      std::string_view prefix;
      bool             nonNumeric = true;
      uint64_t         number     = 0;
      std::string_view fullId;
      };
    auto makeSortKey = [](std::string_view s) -> PlacementSortKey {
      const size_t us = s.rfind('_');
      if(us != std::string_view::npos && us + 1 < s.size()) {
        uint64_t num       = 0;
        bool     allDigits = true;
        for(size_t i = us + 1; i < s.size(); ++i) {
          const char ch = s[i];
          if(ch < '0' || ch > '9') {
            allDigits = false;
            break;
            }
          const uint64_t digit = uint64_t(ch - '0');
          if(num > (std::numeric_limits<uint64_t>::max() - digit) / 10u) {
            allDigits = false;
            break;
            }
          num = num * 10u + digit;
          }
        if(allDigits)
          return {s.substr(0, us), false, num, s};
        return {s.substr(0, us), true, 0, s};
        }
      return {s, true, 0, s};
      };
    std::sort(orderedPlacements.begin(), orderedPlacements.end(), [&](const PlacementDef* a, const PlacementDef* b) {
      const auto ka = makeSortKey(a->id);
      const auto kb = makeSortKey(b->id);
      return std::tie(ka.prefix, ka.nonNumeric, ka.number, ka.fullId) <
             std::tie(kb.prefix, kb.nonNumeric, kb.number, kb.fullId);
      });
    for(const PlacementDef* defPtr : orderedPlacements) {
      const auto& def = *defPtr;
      if(def.disabled)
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
        if(const auto pos = placementPosition(def.pos)) {
          if(world.addItem(sym, *pos) != nullptr)
            ++res.spawnedItems;
          } else {
          std::string scoped;
          const auto waypoint = placementWaypoint(def.waypoint, scoped);
          if(!waypoint.empty() && world.findPoint(waypoint, false) != nullptr && world.addItem(sym, waypoint) != nullptr)
            ++res.spawnedItems;
          }
        }
      }

    // 3. Initial dead NPCs (B_KILLNPC during startup)
    if(!deadRuntimeIds.empty()) {
      for(Npc* npc : spawnedNpcs) {
        if(npc == nullptr)
          continue;
        if(deadRuntimeIds.contains(uint32_t(npc->instanceSymbol())))
          killInitially(*npc);
        }
      }
    }

  // 4. Room guild assignments & mob routines (run on every world enter / INIT_*)
  if(!transferOnly) {
    res.appliedRooms += assignRooms(world,wdef,neighbour!=nullptr,readFlag,addon);
    res.appliedMobs += assignMobRoutines(world,wdef,neighbour!=nullptr,addon);
    }

  }
} // namespace

Npc* regionalNpc(World& world, WorldObjects& objects, size_t instance, bool insert) {
  if(!world.hasJoinedPass() || instance > UINT32_MAX)
    return nullptr;
  const auto& reg = world.contentRegistry();
  const auto* requested = reg.findNpcByRuntimeId(uint32_t(instance));
  const auto* regions=world.regionLayout();
  if(!requested || !regions)
    return nullptr;
  for(const auto& group : regions->npcIdentities()) {
    if(group.addon && !world.hasJoinedAddon())
      continue;
    if(std::find(group.variants.begin(),group.variants.end(),requested->id)==group.variants.end())
      continue;
    for(const auto& name : group.variants) {
      const auto* arch = reg.findNpc(name);
      if(!arch)
        continue;
      auto* npc = objects.findNpcByInstance(arch->runtimeId);
      if(npc==nullptr)
        continue;
      // Only a portal transfer bypasses the normal walk to the new assignment.
      if(insert && !npc->isDead()) {
        auto* rules = dynamic_cast<ModGameRules*>(&world.rules());
        if(group.addon && rules && rules->dialogOwner(arch->runtimeId)==requested->runtimeId)
          return npc;
        if(group.requestedRoutine) {
          if(!world.rules().exchangeNpcRoutine(*npc,requested->dailyRoutine))
            throw std::runtime_error("Missing regional routine for "+requested->id);
          npc->clearAiQueue();
          if(group.addon) {
            const auto* at = npc->currentTaPoint();
            if(!at)
              throw std::runtime_error("Missing regional destination for "+requested->id);
            // resetPositionToTA also heals humans and can grant new equipment.
            npc->setInteraction(nullptr,true);
            npc->clearState(true);
            npc->setPosition(at->groundPos);
            npc->setDirection(at->direction());
            npc->attachToPoint(at);
            npc->updateTransform();
            }
          npc->resumeAiRoutine();
          }
        if(rules) {
          rules->setDialogOwner(arch->runtimeId, requested->runtimeId);
          if(group.addon && rules->storyPrograms())
            if(auto* alias = rules->storyPrograms()->ownedInstance(requested->runtimeId))
              *alias = std::static_pointer_cast<NpcInstance>(npc->handlePtr());
          }
        }
      return npc;
      }
    break;
    }
  return nullptr;
  }

WorldStartupResult RpgWorldStartup::run(World& world, const ContentRegistry& reg,
                                        std::string_view worldName, bool firstTime, StartupFloor* floor,
                                        const FlagReaderFn& readFlag, int32_t currentChapter, int32_t heroGuild) {
  WorldStartupResult res;
  startRegion(res,world,reg,worldName,firstTime,floor,readFlag,currentChapter,heroGuild,nullptr);
  // A save already owns the combined population. Keep one clock, one global
  // startup and one world-enter hook across all resident regions.
  if(world.hasJoinedPass()) {
    const auto* active=WorldRegions::find(world.name());
    if(!active)
      throw std::runtime_error("Regional startup requires a known starting world");
    const auto& other=WorldRegions::neighbour(*active);
    startRegion(res,world,reg,other.world,firstTime,floor,readFlag,currentChapter,heroGuild,&other);
    if(world.hasJoinedAddon()) {
      const auto& addon=world.regionLayout()->addonFrame();
      startRegion(res,world,reg,addon.world,firstTime,floor,readFlag,currentChapter,heroGuild,&addon);
      }
    }
  return res;
  }

void RpgWorldStartup::enterAddon(World& world) {
  // Prepared bases export the placements but omit this STARTUP_ADDONWORLD
  // assignment. Set it at the actual crossing, not during population startup.
  if(auto* rules=dynamic_cast<ModGameRules*>(&world.rules()))
    rules->symbolBridge()->setInt("ENTERED_ADDONWORLD",1);
  const auto& addon=world.regionLayout()->addonFrame();
  WorldStartupResult res;
  startRegion(res,world,world.contentRegistry(),addon.world,true,nullptr,{},world.rules().storyChapterValue(),
              world.player() ? int32_t(world.player()->guild()) : 0,&addon,true);
  }

void RpgWorldStartup::restoreNeighbourRooms(World& world, const FlagReaderFn& readFlag) {
  const auto& other=WorldRegions::neighbour(*WorldRegions::find(world.name()));
  assignRooms(world,world.contentRegistry().findWorldByFile(other.world),true,readFlag);
  }

void RpgWorldStartup::restoreNeighbourRoutines(World& world) {
  const auto& other=WorldRegions::neighbour(*WorldRegions::find(world.name()));
  assignMobRoutines(world,world.contentRegistry().findWorldByFile(other.world),true);
  }

void RpgWorldStartup::applyOverrides(World& world, WorldStartupResult& result) {
  for(const auto& sp : result.deferredSpawns) {
    Npc* spawned = world.addNpc(sp.sym, sp.pos);
    if(spawned == nullptr)
      continue;
    ++result.spawnedNpcs;
    if(sp.yaw.has_value())
      spawned->setDirection(*sp.yaw);
    spawned->updateTransform();
    if(sp.initialDead && !spawned->isDead()) {
      if(spawned->handle().flags != NpcFlag(0))
        spawned->mutableHandle().flags = NpcFlag(0);
      const int32_t hp = spawned->attribute(ATR_HITPOINTS);
      if(hp > 0)
        spawned->changeAttribute(ATR_HITPOINTS, -hp, true);
      ++result.killedNpcs;
      }
    }
  for(const auto& ov : result.overrides) {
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
