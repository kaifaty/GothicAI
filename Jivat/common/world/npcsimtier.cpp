#include "npcsimtier.h"

#include <Tempest/Log>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

#include "chunkresidency.h"

using namespace NpcSimTiers;

Mode NpcSimTiers::parseMode(const char* tier, const char* streaming, bool* valid) {
  if(valid!=nullptr)
    *valid=true;
  Mode ret=Mode::Auto;
  if(tier==nullptr || tier[0]=='\0' || std::strcmp(tier,"auto")==0)
    ret=Mode::Auto;
  else if(std::strcmp(tier,"full")==0)
    ret=Mode::Full;
  else if(std::strcmp(tier,"simplified")==0)
    ret=Mode::Simplified;
  else if(std::strcmp(tier,"physics")==0)
    ret=Mode::Physics;
  else if(valid!=nullptr)
    *valid=false;
  if(streaming!=nullptr && std::strcmp(streaming,"0")==0)
    ret=Mode::Full;
  return ret;
  }

Mode NpcSimTiers::mode() {
  static const Mode value=[] {
    const char* tier=std::getenv("JIVAT_NPC_SIM_TIER");
    const char* streaming=std::getenv("JIVAT_STREAMING");
    bool valid=true;
    const Mode ret=parseMode(tier,streaming,&valid);
    if(!valid)
      Tempest::Log::e("JIVAT_NPC_SIM_TIER=",tier," is not auto, full, simplified or physics: using auto");
    if(tier!=nullptr && tier[0]!='\0')
      Tempest::Log::i("NPC simulation tier: ",name(ret),(ret==Mode::Full && streaming!=nullptr &&
                      std::strcmp(streaming,"0")==0 ? " (JIVAT_STREAMING=0)" : ""));
    return ret;
    }();
  return value;
  }

const char* NpcSimTiers::name(Mode mode) {
  switch(mode) {
    case Mode::Auto:       return "auto";
    case Mode::Full:       return "full";
    case Mode::Simplified: return "simplified";
    case Mode::Physics:    return "physics";
    }
  return "?";
  }

const char* NpcSimTiers::name(NpcSimTier tier) {
  return tier==NpcSimTier::Full ? "full" : "simplified";
  }

bool NpcSimTiers::inPhysicsRange(const Tempest::Vec3& focus,const Tempest::Vec3& actor) {
  const float dx=actor.x-focus.x, dz=actor.z-focus.z;
  return dx*dx+dz*dz<=PhysicsRadius*PhysicsRadius;
  }

NpcSimTier NpcSimTiers::desired(Mode mode, bool hero, bool alwaysFull, const ChunkResidency* residency,
                                ChunkId cell, NpcSimTier previous) {
  if(hero || alwaysFull)
    return NpcSimTier::Full;
  switch(mode) {
    case Mode::Full:
    case Mode::Physics: // WorldObjects refines this per actor from the live player position.
      return NpcSimTier::Full;
    case Mode::Simplified:
      return NpcSimTier::Simplified;
    case Mode::Auto:
      break;
    }
  if(residency==nullptr)
    return NpcSimTier::Full;
  // The previous tier selects the Near exit radius, exactly as a vob view
  // keeps its previous residency state.
  const auto before=previous==NpcSimTier::Full ? ChunkResidency::State::Near : ChunkResidency::State::Outside;
  return residency->desired(cell,before)==ChunkResidency::State::Near ? NpcSimTier::Full : NpcSimTier::Simplified;
  }

std::string Stats::probeFields() const {
  char buf[1280];
  std::snprintf(buf,sizeof(buf),
                "npc_full=%zu npc_simplified=%zu npc_to_full=%llu npc_to_simplified=%llu "
                "npc_full_tick_ms=%.6f npc_simplified_tick_ms=%.6f npc_full_tick_ms_total=%.3f "
                "npc_simplified_tick_ms_total=%.3f npc_tier_ticks=%llu npc_tier_mode=%s npc_native_combat_ticks=%llu "
                "npc_native_mobsi_approach_ticks=%llu npc_graph_fp_load_resolutions=%llu "
                "npc_graph_fallback_ground=%llu npc_graph_fallback_segment=%llu npc_graph_fallback_ticks=%llu "
                "far_combat_ms=%.3f far_mobsi_ms=%.3f far_fallback_ms=%.3f far_graph_ms=%.3f far_other_ms=%.3f "
                "far_combat_n=%llu far_mobsi_n=%llu far_fallback_n=%llu far_graph_n=%llu far_other_n=%llu "
                "society_walk_due=%llu society_walk_steps=%llu society_walk_actors=%llu society_walk_returns=%llu "
                "society_walk_deferred=%llu society_walk_holds=%llu society_walk_materializations=%llu society_walk_owned=%llu society_walk_interval_actors=%llu society_walk_slots_skipped=%llu",
                full,simplified,(unsigned long long)toFull,(unsigned long long)toSimplified,
                fullTickMs,simplifiedTickMs,fullTickMsTotal,simplifiedTickMsTotal,
                (unsigned long long)ticks,name(mode),(unsigned long long)nativeCombatNpcTicks,
                (unsigned long long)nativeMobsiApproachNpcTicks,(unsigned long long)fpLoadResolutions,
                (unsigned long long)graphFallbackGround,(unsigned long long)graphFallbackSegment,
                (unsigned long long)graphFallbackNpcTicks,
                classMsTotal[FarCombat],classMsTotal[FarMobsi],classMsTotal[FarFallback],classMsTotal[FarGraph],classMsTotal[FarOther],
                (unsigned long long)classCount[FarCombat],(unsigned long long)classCount[FarMobsi],
                (unsigned long long)classCount[FarFallback],(unsigned long long)classCount[FarGraph],
                (unsigned long long)classCount[FarOther],(unsigned long long)societyWalkDue,(unsigned long long)societyWalkSteps,
                (unsigned long long)societyWalkActors,(unsigned long long)societyWalkReturns,
                (unsigned long long)societyWalkDeferred,(unsigned long long)societyWalkHolds,
                (unsigned long long)societyWalkMaterializations,(unsigned long long)societyWalkOwned,
                (unsigned long long)societyWalkIntervalActors,(unsigned long long)societyWalkSlotsSkipped);
  return std::string(buf)+" society_walk_index_steps="+std::to_string(societyWalkIndexSteps)+
         " far_fighters="+std::to_string(farFighters)+" far_strikes="+std::to_string(farStrikes)+
         " far_fight_ms_total="+std::to_string(farFightMs)+
         " far_idle_sleeping="+std::to_string(farIdleSleeping)+
         " far_monster_sleeping="+std::to_string(farMonsterSleeping)+
         " far_idle_sleeps="+std::to_string(farIdleSleeps)+
         " far_idle_wakes="+std::to_string(farIdleWakes)+
         " far_idle_skipped="+std::to_string(farIdleSkipped);
  }

bool NpcSimTiers::farClassProfile() {
  static const bool on = []{
    const char* v = std::getenv("JIVAT_FAR_CLASS_PROFILE");
    return v!=nullptr && std::string_view(v)=="1";
    }();
  return on;
  }
